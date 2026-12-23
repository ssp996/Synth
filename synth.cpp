#include <iostream>
#define _USE_MATH_DEFINES
#include <cmath>
#include <atomic>
#include <array>
#include <cstring>

#include "miniaudio.h"
#include "ui.hpp"

constexpr std::size_t MAX_HARMONICS = 256;
constexpr std::size_t LFO_OCTAVES = 4;
constexpr float LN_1000 = 6.907755f;

std::atomic<bool> global_is_playing{false};

enum class ADSRState{
    IDLE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE
};

enum class DragTarget{
    NONE,
    ATTACK_Y,
    DECAY_Y,
    ATTACK_X,
    DECAY_X,
    RELEASE_X
};  

struct iVec2{
    int x;
    int y;
};

class Envelope
{
    private:
        float attack_target; //peak
        float decay_target; //sustain value

        float attack_time;
        float decay_time;
        float release_time;

        double sample_rate;

        float attack_coeff;
        float decay_coeff;
        float release_coeff;

        bool was_key_down;

        ADSRState state;

        float net_time;

        float draw_scale = 350.0f;
        float v_scale = 90.0f;

        float draw_attack_coeff;
        float draw_decay_coeff;
        float draw_release_coeff;
        
        float scaled_attack_time;
        float scaled_decay_time;
        float scaled_release_time;

        float attack_end; 
        float decay_end;
        float release_end;

        std::vector<Vector2> draw_points;
        DragTarget active_drag = DragTarget::NONE;

        void calculate_coefficients()
        {
            attack_coeff = 1.0f - std::exp(-2.0f / (attack_time * static_cast<float>(sample_rate)));
            decay_coeff   = 1.0f - std::exp(-5.0f / (decay_time * static_cast<float>(sample_rate)));
            release_coeff = 1.0f - std::exp(-5.0f / (release_time * static_cast<float>(sample_rate)));
        }

        void calculate_draw_coefficients()
        {
            draw_attack_coeff = 1.0f - std::exp(-2.0f / (attack_time * static_cast<float>(draw_scale)));
            draw_decay_coeff   = 1.0f - std::exp(-5.0f / (decay_time * static_cast<float>(draw_scale)));
            draw_release_coeff = 1.0f - std::exp(-5.0f / (release_time * static_cast<float>(draw_scale))); 
            
            scaled_attack_time = attack_time * draw_scale;
            scaled_decay_time = decay_time * draw_scale;
            scaled_release_time = release_time * draw_scale;
  
            attack_end  = (scaled_attack_time  / 2.0f) * LN_1000;
            decay_end   = attack_end + (scaled_decay_time   / 5.0f) * LN_1000;
            release_end = decay_end  + (scaled_release_time / 5.0f) * LN_1000;
        }

    public:
        Envelope(float att_target, float dec_target, float att_time, float dec_time, float rel_time, double sample_rate) : 
        attack_target(att_target), 
        decay_target(dec_target),
        attack_time(att_time),
        decay_time(dec_time),
        release_time(rel_time),
        sample_rate(sample_rate) 
        {
            calculate_coefficients();

            state = ADSRState::IDLE;
            was_key_down = false;
            sustain_note = false;
            env_value = 0.0f;

            net_time = attack_time + decay_time + release_time;

            calculate_draw_coefficients();
            calculate_draw_points();
        };

        float env_value;
        bool sustain_note;
        bool allow_crossing = false;
        bool active = true;

        float envelope_step(bool key_down)
        {
            if (key_down && !was_key_down)
            {
                state = ADSRState::ATTACK;
            }
            else if (!key_down && was_key_down && state != ADSRState::IDLE)
            {
                state = ADSRState::RELEASE;
            }
            was_key_down = key_down;

            if (state == ADSRState::IDLE)
            {
                env_value = 0.0f;
            }
            else if(state == ADSRState::ATTACK)
            {
                env_value += (attack_target - env_value) * attack_coeff;
                if (attack_target - env_value < attack_target * 0.001f) 
                {
                    env_value = attack_target;
                    state = ADSRState::DECAY;
                }
            }
            else if (state == ADSRState::DECAY)
            {
                env_value += (decay_target - env_value) * decay_coeff;
                float decay_floor = std::max(std::abs(attack_target - decay_target) * 0.001f, 0.0001f);
                if (std::abs(env_value - decay_target) < decay_floor)
                {
                    env_value = decay_target;
                    state = (decay_target <= 0.0f) ? ADSRState::IDLE : ADSRState::SUSTAIN;
                }
            }
            else if (state == ADSRState::SUSTAIN)
            {
                env_value = decay_target;
            }
            else if (state == ADSRState::RELEASE)
            {
                env_value -= env_value * release_coeff;

                float release_floor = std::max(decay_target * 0.001f, 0.0001f);
                if (env_value <= release_floor)
                {
                    env_value = 0.0f;
                    state = ADSRState::IDLE;
                }
            }

            return env_value;
        }

        float env_func(float t, float scale)
        {            
            if (t <= attack_end)
            {
                float exp_argument =  -2.0f / scaled_attack_time * t;

                float exp_term = static_cast<float>(std::exp(exp_argument));

                return scale * attack_target * (1 - exp_term);
            }
            else if (t > attack_end && t <= decay_end)
            {
                float exp_argument = -5.0f / scaled_decay_time * (t - attack_end);

                float exp_term = static_cast<float>(std::exp(exp_argument));

                return scale * (decay_target + (attack_target - decay_target) * exp_term);
            }
            else if (t > decay_end && t <= release_end)
            {
                float exp_argument = -5.0f / scaled_release_time * (t - decay_end);

                float exp_term = static_cast<float>(std::exp(exp_argument));

                return scale * decay_target * exp_term;
            }
            else 
            {
                return 0.0f;
            }
        }

        void calculate_draw_points()
        {
            float e;

            for (int i = 0; i < draw_scale; i += 5)
            {
                e = env_func(i, v_scale);
                
                if (i + 25 < 375)
                {
                    draw_points.push_back(Vector2{(float)(i + 25), (float)300 - e});
                }
            }
        }

        void move_envelope_line(Vector2 mouse_pos)
        {
            float attack_target_line = 300.0f - v_scale * attack_target;
            float decay_target_line  = 300.0f - v_scale * decay_target;
            float attack_end_line = 25.0f + attack_end;
            float decay_end_line = 25.0f + decay_end;
            float release_end_line = 25.0f + release_end;

            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                if (std::abs(mouse_pos.y - attack_target_line) < 5.0f)
                {
                    active_drag = DragTarget::ATTACK_Y;
                }
                else if (std::abs(mouse_pos.y - decay_target_line) < 5.0f)
                {
                    active_drag = DragTarget::DECAY_Y;
                }
                else if (std::abs(mouse_pos.x - attack_end_line) < 5.0f)
                {
                    active_drag = DragTarget::ATTACK_X;
                }
                else if (std::abs(mouse_pos.x - decay_end_line) < 5.0f)
                {
                    active_drag = DragTarget::DECAY_X;
                }
                else if (std::abs(mouse_pos.x - release_end_line) < 5.0f)
                {
                    active_drag = DragTarget::RELEASE_X;
                }
                
            }

            float top_limit    = 300.0f - (1.2f * v_scale);
            float bottom_limit = 300.0f;

            if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
            {
                active_drag = DragTarget::NONE;
                return;
            }

            bool ctrl_held = IsKeyDown(KEY_LEFT_CONTROL);

            if (active_drag == DragTarget::ATTACK_Y)
            {
                float max_y = allow_crossing ? bottom_limit : (decay_target_line - 1.0f);
                float new_y = std::clamp(mouse_pos.y, top_limit, max_y);
                attack_target = (300.0f - new_y) / v_scale;
            }
            else if (active_drag == DragTarget::DECAY_Y)
            {
                float min_y = allow_crossing ? top_limit : (attack_target_line + 1.0f);
                float new_y = std::clamp(mouse_pos.y, min_y, bottom_limit);
                decay_target = (300.0f - new_y) / v_scale;
            }
            else if (active_drag == DragTarget::ATTACK_X)
            {
                if (ctrl_held)
                {
                    float new_x = std::clamp(mouse_pos.x, 26.0f, decay_end_line - 1.0f);
                    attack_time = (2.0f * (new_x - 25.0f)) / (draw_scale * LN_1000);
                    decay_time  = (5.0f * (decay_end_line - new_x)) / (draw_scale * LN_1000);
                }
                else 
                {
                    float tail_width = release_end_line - attack_end_line;
                    float max_x = std::max(26.0f, 374.0f - tail_width);
                    float new_x = std::clamp(mouse_pos.x, 26.0f, max_x);
                    attack_time = (2.0f * (new_x - 25.0f)) / (draw_scale * LN_1000);
                }
            }
            else if (active_drag == DragTarget::DECAY_X)
            {
                if (ctrl_held)
                {
                    float new_x = std::clamp(mouse_pos.x, attack_end_line + 1.0f, release_end_line - 1.0f);
                    decay_time   = (5.0f * (new_x - attack_end_line)) / (draw_scale * LN_1000);
                    release_time = (5.0f * (release_end_line - new_x)) / (draw_scale * LN_1000);
                }
                else 
                {
                    float release_width = release_end_line - decay_end_line;
                    float max_x = std::max(attack_end_line + 1.0f, 374.0f - release_width);
                    float new_x = std::clamp(mouse_pos.x, attack_end_line + 1.0f, max_x);
                    decay_time = (5.0f * (new_x - attack_end_line)) / (draw_scale * LN_1000);
                }
                
            }
            else if (active_drag == DragTarget::RELEASE_X)
            {
                float new_x = std::clamp(mouse_pos.x, decay_end_line + 1.0f, 374.0f);
                release_time = (5.0f * (new_x - decay_end_line)) / (draw_scale * LN_1000);
            }

            if (active_drag != DragTarget::NONE)
            {
                calculate_coefficients();
                calculate_draw_coefficients();
                draw_points.clear();
                calculate_draw_points();
            }
        }


        void draw_envelope()
        {
            DrawLineV({25, 300 - (v_scale * attack_target)}, {375, 300 - (v_scale * attack_target)}, WHITE);
            DrawLineV({25, 300 - (v_scale * decay_target)}, {375, 300 - (v_scale * decay_target)}, WHITE);

            DrawLineV({25 + (attack_end), 100}, {25 + (attack_end), 300}, WHITE);
            DrawLineV({25 + (decay_end), 100}, {25 + (decay_end), 300}, WHITE);
            DrawLineV({25 + (release_end), 100}, {25 + (release_end), 300}, WHITE);

            DrawLineStrip(draw_points.data(), draw_points.size(), BLUE);
        }
};

struct LFO{
    std::atomic<float> frequency;
    std::atomic<float> amplitude;

    LFO(float freq = 1.0f, float amp = 0.0f)
        : frequency(freq), amplitude(amp) {}

    //copy constructor 
    LFO(const LFO& other)
        : frequency(other.frequency.load()),
          amplitude(other.amplitude.load()) {}
};

class Note
{
    public:
        Note(float freq, const Envelope& e, const LFO& lfo, std::size_t harmonics) : env(e), 
        low_frequency_oscillator(lfo), 
        n_harmonics(harmonics), 
        pitch_env(1.0f, 1.0f, 0.01f, 0.1f, 0.1f, 48000.0)
        {

            base_frequency.store(freq);
            
            if (harmonics > MAX_HARMONICS) 
            {
                std::cout << "too many harmonics" << std::endl;
                exit(1);
            }


            for (int h = 0; h < n_harmonics; h++)
            {
                curr_amps[h].store(1.0f/((h + 1) * (h + 1)));
            }

            
        }
        std::size_t n_harmonics;
        std::atomic<float>master_volume{0.2f};
        std::atomic<float> base_frequency;
        std::array<std::atomic<float>, MAX_HARMONICS> curr_amps{};
        std::array<double, MAX_HARMONICS> phase{};
        std::atomic<float> pitch_env_depth{3.0f};

        Envelope env;
        Envelope pitch_env;
        LFO low_frequency_oscillator;

        double lfo_phase = 0.0;
        std::atomic<bool> is_playing = false;
        std::atomic<float> cutoff_frequency{20000.0f};
        float low_pass_state = 0.0f;
        float freq_mult = 1.0f;
        double const_phase = 0.0;

        void set_triangle_wave()
        {
            const float scale = 8.0f / static_cast<float>(M_PI * M_PI);

            for (int h = 0; h < n_harmonics; h++)
            {
                int harmonic_num = h + 1;

                if (harmonic_num % 2 == 1)
                {
                    int k = h / 2;

                    float sign = (k % 2 == 0) ? 1.0f : -1.0f;

                    curr_amps[h].store(scale * sign / (harmonic_num * harmonic_num));
                }
                else 
                {
                    curr_amps[h].store(0.0f);
                }
            }
            for (int h = n_harmonics; h < MAX_HARMONICS; h++)
            {
                curr_amps[h].store(0.0f);
            }
        }

        void set_square_wave()
        {
            const float scale = 4.0f / static_cast<float>(M_PI);

            for (int h = 0; h < n_harmonics; h++)
            {
                int harmonic_num = h + 1;

                if (harmonic_num % 2 == 1)
                { 
                    curr_amps[h].store(scale / harmonic_num);
                }
                else 
                {
                    curr_amps[h].store(0.0f);
                }
            }
            for (int h = n_harmonics; h < MAX_HARMONICS; h++)
            {
                curr_amps[h].store(0.0f);
            }
        }

        void set_sawtooth_wave()
        {
            const float scale = 2.0f / static_cast<float>(M_PI);

            for (int h = 0; h < n_harmonics; h++)
            {   
                int harmonic_num = h + 1;
                float sign = (harmonic_num % 2 == 0) ? 1.0f : -1.0f;

                curr_amps[h].store(scale * sign / harmonic_num);
            }
            for (int h = n_harmonics; h < MAX_HARMONICS; h++)
            {
                curr_amps[h].store(0.0f);
            }
        }

        void set_custom_wave(const std::vector<float> constants, float scale)
        {
            if (constants.size() <= n_harmonics)
            {
                for (int h = 0; h < constants.size(); h++)
                {
                    curr_amps[h].store(scale * constants[h]);
                }
                for (int h = constants.size(); h < n_harmonics; h++)
                {
                    curr_amps[h].store(0.0f);
                }
            }
            else 
            {
                std::cout << "number of constants exceeds max harmonic count, limiting to max harmonics = " << n_harmonics << std::endl;

                for (int h = 0; h < n_harmonics; h++)
                {
                    curr_amps[h].store(scale * constants[h]);
                }
            }
        }

        void clear_wave()
        {
            curr_amps[0].store(1.0f);
            for (int h = 1; h < n_harmonics; h++)
            {
                curr_amps[h].store(0.0f);
            }     
        }
};

float a_square(int k)
{
    return ((k + 1) % 2 == 1) ? 1.0f/((float)k + 1) : 0.0f;
}

float a_triangle(int k)
{
    int harmonic_num = k + 1;

    if (harmonic_num % 2 == 1)
    {
        int j = k / 2;

        float sign = (j % 2 == 0) ? 1.0f : -1.0f;

        return sign / (harmonic_num * harmonic_num);
    }
    else 
    {
       return 0.0f;
    }    
}

float a_saw(int k)
{
    int harmonic_num = k + 1;
    float sign = (harmonic_num % 2 == 0) ? 1.0f : -1.0f;   

    return sign / harmonic_num;
}

struct Keybind{
    int key;
    std::vector<Note*> notes;
};

class Synth
{
    public:
        Synth(std::vector<Note*> notes)
        {
            pNotes = notes;
            n_notes = notes.size();
        }
        std::atomic<std::size_t> n_notes;
        std::vector<Note*> pNotes;

        void add_note(Note* note)
        {
            n_notes.fetch_add(1);
            pNotes.push_back(note); 
        }
};

void data_callback2(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount)
{
    float* out = (float*)pOutput;
    std::memset(out, 0, frameCount * 2 * sizeof(float));  

    constexpr float TARGET_RMS = 0.7071f;

    const double sample_rate = pDevice->sampleRate;
    const double nyquist = sample_rate * 0.5;
    const double two_pi = 2.0 * M_PI;

    auto* synth = static_cast<Synth*>(pDevice->pUserData);
    const std::size_t note_count = synth->n_notes.load();

    for (std::size_t n = 0; n < note_count; n++)
    {
        Note* note = synth->pNotes[n];

        const float freq = note->base_frequency.load();
        const float vol = note->master_volume.load();
        const bool playing = note->is_playing.load();
        const float pitch_env_depth = note->pitch_env_depth.load();

        std::array<float, MAX_HARMONICS> gain{};
        std::size_t active_harmonics = 0;
        double sum_sq = 0.0;


        for (std::size_t h = 0; h < note->n_harmonics; h++)     
        {
            double ratio = (double)freq * (h + 1) / nyquist;
            if (ratio >= 1.0) break;

            double x = M_PI * ratio;
            float sigma = (x < 1e-9) ? 1.0f : (float)(std::sin(x) / x);

            gain[h] = note->curr_amps[h].load() * sigma;
            sum_sq += (double)gain[h] * gain[h];
            active_harmonics = h + 1;
        }           
        

        double rms = std::sqrt(0.5 * sum_sq);
        float  norm = (rms > 1e-6) ? (float)(TARGET_RMS / rms) : 0.0f;

        for (std::size_t h = 0; h < active_harmonics; h++) gain[h] *= norm;

        double phase_inc = two_pi * freq / sample_rate;
        double phase = note->const_phase;

        const float  base_cutoff = note->cutoff_frequency.load();
        const float  lfo_depth   = note->low_frequency_oscillator.amplitude.load();
        const double lfo_inc     = two_pi * note->low_frequency_oscillator.frequency.load() / sample_rate;
    
        double lfo_phase = note->lfo_phase;

        for (ma_uint32 i = 0; i < frameCount; i++)
        {
            float amp_env = note->env.envelope_step(playing);
            float pitch_env = note->pitch_env.envelope_step(playing);

            bool pitch_env_active = note->pitch_env.active;

            if (amp_env > 0.0f)
            {
                const float lfo = (float)std::sin(lfo_phase);   
                if (playing)
                {  
                    lfo_phase += lfo_inc;
                    if (lfo_phase >= two_pi) lfo_phase -= two_pi;
                }
                else 
                {
                    lfo_phase = 0.0;
                }

                double current_phase_inc;
                if (pitch_env_active)
                {
                    float current_freq = freq * std::exp2(pitch_env * pitch_env_depth);
                    current_phase_inc = two_pi * current_freq / sample_rate;
                    phase_inc = current_phase_inc;
                }

                const double c2 = 2.0 * std::cos(phase);
                double s_prev = 0.0;
                double s_cur = std::sin(phase);
                double acc = 0.0;

                for (std::size_t h = 0; h < active_harmonics; h++)
                {
                    acc += gain[h] * s_cur;
                    double s_next = c2 * s_cur - s_prev;
                    s_prev = s_cur;
                    s_cur = s_next;
                }

                float s = (float)acc * vol * amp_env; 

                float cutoff = base_cutoff * std::exp2(lfo * lfo_depth * LFO_OCTAVES);
                cutoff = std::clamp(cutoff, 20.0f, (float)nyquist);
                float lp_coeff = 1.0f - std::exp(-(float)two_pi * cutoff / (float)sample_rate);
                
                note->low_pass_state += (s - note->low_pass_state) * lp_coeff;

                out[i * 2] += note->low_pass_state;
                out[i * 2 + 1] += note->low_pass_state;
            }
            else
            {
                lfo_phase = 0.0;
            }

            phase += phase_inc;
            if (phase >= two_pi) phase -= two_pi;
        }

        note->const_phase = phase;
        note->lfo_phase   = lfo_phase;
    }

    for (ma_uint32 i = 0; i < frameCount * 2; i++)
        out[i] = std::tanh(out[i]); 
}

void handle_key(Note& n, int key)
{
    if (n.env.sustain_note)
    {
        if (IsKeyPressed(key))
        {
            n.is_playing.store(!n.is_playing.load());
        }
    }
    else 
    {
        n.is_playing.store(IsKeyDown(key));
    }
}

void draw_envelopes(int width, int vscale, const Synth& S)
{
    std::size_t n = S.n_notes.load();

    int w = (width - 100) / (n - 1);

    for (std::size_t x = 0; x < n; x++)
    {
        Note* n = S.pNotes[x];

        DrawCircle(50 + (w * x), 200 - (n->env.env_value * vscale), 3.0f, WHITE);   
    }
}


int main()
{   
    Envelope e(1.2f, 0.6f, 0.02f, 0.2f, 0.4f, 48000.0);

    //freq, amp
    LFO lfo(5.0f, 1.0f);

    Note n(40.0f, e, lfo, 256);
    Note n2(120.0f, e, lfo, 32);
    Note n3(140.0f, e, lfo, 32);
    Note n4(160.0f, e, lfo, 32);
    Note n5(180.0f, e, lfo, 32);

    n.clear_wave();
    n.pitch_env.allow_crossing = true;
    n2.set_square_wave();
    n3.set_sawtooth_wave();
    n4.set_triangle_wave();
    n5.clear_wave();

    ContinuousSlider s({100, 300}, {300, 300}, 120.0f, 500.0f);

    Rectangle lfo_box = {.x = 50.0f, .y = 300.0f, .width = 30.0f, .height = 10.0f};
    TextBox lfo_freq(lfo_box, 1.0f, 0.1f, 50.0f);
    lfo_freq.update(lfo.frequency);

    std::vector<Note*> notes = {&n, &n2, &n3, &n4, &n5};

    Synth S(notes);

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format   = ma_format_f32; //32 bit float pcm
    config.playback.channels = 2; // stereo
    config.sampleRate        = 48000; //48 khz
    config.dataCallback      = data_callback2;
    config.pUserData = &S;

    ma_device device;

    if (ma_device_init(NULL, &config, &device) != MA_SUCCESS)
    {
        return -1;
    }

    InitWindow(400, 400, "bruh");
    SetTargetFPS(60);

    ma_device_start(&device);

    while (!WindowShouldClose())
    {
        Vector2  mouse_pos = GetMousePosition();
        
        handle_key(n, KEY_A);
        handle_key(n2, KEY_S);
        handle_key(n3, KEY_D);
        handle_key(n4, KEY_F);
        handle_key(n5, KEY_G);

        if (IsKeyPressed(KEY_SPACE)) n.pitch_env.active = !n.pitch_env.active;


        int lfo_box_updated = lfo_freq.mod_text(mouse_pos); 
        if (lfo_box_updated)
        {
            lfo_freq.update(n2.low_frequency_oscillator.frequency);
        }

        int n2_slid = s.slide(mouse_pos);
        if (n2_slid)
            s.update(n2.base_frequency);

        n.pitch_env.move_envelope_line(mouse_pos);
        /* n.env.move_envelope_line(mouse_pos); */

        BeginDrawing();
        ClearBackground(BLACK);
        n.pitch_env.draw_envelope();
        /* n.env.draw_envelope(); */
        /* draw_envelopes(400, 50, S); */
        s.draw_slider();
        lfo_freq.draw_textbox();
        
        EndDrawing();
    }

    CloseWindow();
    ma_device_uninit(&device);

    return 0;
}