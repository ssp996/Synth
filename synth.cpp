#include <iostream>
#define _USE_MATH_DEFINES
#include <cmath>
#include <atomic>
#include <array>
#include <cstring>

#include "miniaudio.h"
#include "ui.hpp"

constexpr std::size_t MAX_HARMONICS = 256;

std::atomic<bool> global_is_playing{false};

enum class ADSRState{
    IDLE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE
};

struct iVec2{
    int x;
    int y;
};

struct Envelope{
    float attack_target; //peak
    float decay_target; //sustain value

    float attack_coeff;
    float decay_coeff;
    float release_coeff;

    float env_value;

    bool was_key_down;
    bool sustain_note;

    double sample_rate;

    ADSRState state;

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
            if (attack_target - env_value < 0.001f) 
            {
                env_value = attack_target;
                state = ADSRState::DECAY;
            }
        }
        else if (state == ADSRState::DECAY)
        {
            env_value += (decay_target - env_value) * decay_coeff;
            if (std::abs(env_value - decay_target) < 0.001f)
            {
                env_value = decay_target;
                state = ADSRState::SUSTAIN;
            }
        }
        else if (state == ADSRState::SUSTAIN)
        {
            env_value = decay_target;
        }
        else if (state == ADSRState::RELEASE)
        {
            env_value -= env_value * release_coeff;

            if (env_value <= 0.001f)
            {
                env_value = 0.0f;
                state = ADSRState::IDLE;
            }
        }

        return env_value;
    }
};

void default_envelope(Envelope& e, double sample_rate, bool sustain)
{
    e.state = ADSRState::IDLE;
    e.was_key_down = false;
    e.sustain_note = sustain;
    e.sample_rate = 48000.0;
    e.attack_target = 1.0f;
    e.decay_target = 0.6f;
    e.env_value = 0.0f;

    float attack_time = 0.02f;
    float decay_time = 0.2f;
    float release_time = 0.4f;

    e.attack_coeff = 1.0f - std::exp(-2.0f / (attack_time * static_cast<float>(sample_rate)));
    e.decay_coeff   = 1.0f - std::exp(-5.0f / (decay_time * static_cast<float>(sample_rate)));
    e.release_coeff = 1.0f - std::exp(-5.0f / (release_time * static_cast<float>(sample_rate)));
}

void quiet_envelope(Envelope& e, double sample_rate, bool sustain)
{
    e.state = ADSRState::IDLE;
    e.was_key_down = false;
    e.sustain_note = sustain;
    e.sample_rate = 48000.0;
    e.attack_target = 0.7f;
    e.decay_target = 0.25f;
    e.env_value = 0.0f;

    float attack_time = 0.02f;
    float decay_time = 0.2f;
    float release_time = 0.4f;

    e.attack_coeff = 1.0f - std::exp(-2.0f / (attack_time * static_cast<float>(sample_rate)));
    e.decay_coeff   = 1.0f - std::exp(-5.0f / (decay_time * static_cast<float>(sample_rate)));
    e.release_coeff = 1.0f - std::exp(-5.0f / (release_time * static_cast<float>(sample_rate)));
}

class Note
{
    public:
        Note(float freq, Envelope& e, std::size_t harmonics)
        {
            env = e;
            base_frequency.store(freq);
            
            if (harmonics > MAX_HARMONICS) 
            {
                std::cout << "too many harmonics" << std::endl;
                exit(1);
            }

            n_harmonics = harmonics;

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
        Envelope env;
        std::atomic<bool> is_playing = false;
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
        Synth(Note** notes, std::size_t n)
        {
            n_notes.store(n);
            for (int i = 0; i < n; i++)
            {
                pNotes.push_back(notes[i]);
            }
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

        double rms  = std::sqrt(0.5 * sum_sq);
        float  norm = (rms > 1e-6) ? (float)(TARGET_RMS / rms) : 0.0f;

        for (std::size_t h = 0; h < active_harmonics; h++) gain[h] *= norm;

        const double phase_inc = two_pi * freq / sample_rate;
        double phase = note->const_phase;

        for (ma_uint32 i = 0; i < frameCount; i++)
        {
            float env = note->env.envelope_step(playing);

            if (env > 0.0f)
            {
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

                float s = (float)acc * vol * env;     
                out[i * 2] += s;
                out[i * 2 + 1] += s;
            }

            phase += phase_inc;
            if (phase >= two_pi) phase -= two_pi;
        }

        note->const_phase = phase;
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
    Envelope e{};
    default_envelope(e, 48000.0, true);

    Note default_note(120.0f, e, 256);
    default_note.clear_wave();

    Envelope quiet{};
    quiet_envelope(quiet, 48000.0, true);

    Note square(120.0f, quiet, 256);
    square.set_square_wave();

    Note saw(140.0f, quiet, 256);
    saw.set_sawtooth_wave();

    Note saw2(210.0f, quiet, 256);
    saw2.set_sawtooth_wave();

    Note triangle(120.0f, e, 256);
    triangle.set_triangle_wave();

    std::vector<float> custom_amps;

    float sq_const = 4.0f / (float)M_PI;
    float tri_const = 8.0f / (float)(M_PI * M_PI);
    float comb_avg = (sq_const + tri_const)/2.0f;

    for (int k = 0; k < 256; k++)
    { 
        float saw_sign = ((k + 1) % 2 == 1) ? -1.0f : 1.0f;
        custom_amps.push_back(a_square(k) + a_triangle(k / 3) + saw_sign * a_saw(k / 5));
    }

    Note custom(120.0f, quiet, 256);
    custom.set_custom_wave(custom_amps, comb_avg);

    constexpr std::size_t n_notes = 6;         
    Note* notes[n_notes] = {&default_note, &square, &saw, &saw2, &triangle, &custom};

    Keybind bindings[] = {
        {KEY_Q, {&default_note}},
        {KEY_W, {&square}},
        {KEY_E, {&saw}},
        {KEY_R, {&saw2}},
        {KEY_T, {&triangle}},
        {KEY_Y, {&custom}},
    };

    Synth S(notes, n_notes);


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

    std::vector<float> frequencies = {
        82.41f,
        110.0f,
        146.83f,
        196.00f,
        246.94f,
        329.63f
    };

    Slider<float> s({100, 100}, {300, 100}, 6, frequencies);
    s.rkey = KEY_D;
    s.lkey = KEY_A;

    ContinuousSlider s2({100, 300}, {300, 300}, 0.0f, 1.0f);

    while (!WindowShouldClose())
    {
        Vector2  mouse_pos = GetMousePosition();
        
        for (auto& b : bindings)
        {
            if (b.notes[0]->env.sustain_note)
            {
                if (IsKeyPressed(b.key))
                {
                    bool new_state = !b.notes[0]->is_playing.load();  
                    for (Note* n : b.notes) 
                    {
                        n->is_playing.store(new_state);
                    }
                }
            }
            else
            {
                bool down = IsKeyDown(b.key);
                for (Note* n : b.notes) 
                {
                    n->is_playing.store(down);
                }
            }
        }

            
        int hopped = s.hop(mouse_pos);
        int slid = s2.slide(mouse_pos);
        int modded = s2.mod_text(mouse_pos);

        for (int i = 0; i < S.n_notes; i++)
        {
            Note* n = S.pNotes[i];
            /* if (hopped) s.update(n->base_frequency); */
            if (slid || modded) s2.update(n->master_volume);
        }
        

        BeginDrawing();

        ClearBackground(BLACK);
        s.draw_slider();
        s2.draw_slider();
        draw_envelopes(400, 20, S);
        
        EndDrawing();
    }

    CloseWindow();
    ma_device_uninit(&device);

    return 0;
}