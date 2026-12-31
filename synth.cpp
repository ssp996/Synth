#include <iostream>
#define _USE_MATH_DEFINES
#include <cmath>
#include <atomic>
#include <array>
#include <cstring>
#include <optional>

#include "miniaudio.h"
#include "ui.hpp"

constexpr std::size_t MAX_HARMONICS = 256;
constexpr std::size_t LFO_OCTAVES = 4;
constexpr float LN_1000 = 6.907755f;
constexpr float PITCH_LFO_MAX_SEMITONES = 2.0f;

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

enum class EditorView {
    MAIN,
    AMP_ENV,
    PITCH_ENV,
    LP_ENV,
    AMP_LFO,
    PITCH_LFO,
    LP_LFO,
    WAVE_SELECT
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

        int x_left = 25;
        int x_right = 775;
        int y_top = 5;
        int y_bottom = 395;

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

            float plot_width  = static_cast<float>(x_right - x_left);  
            float plot_height = static_cast<float>(y_bottom - y_top);  

            v_scale    = plot_height / 1.2f;

            draw_scale = plot_width / 2.0f;

            calculate_draw_coefficients();
            calculate_draw_points();
        };

        float env_value;
        bool sustain_note;
        bool allow_crossing = false;
        std::atomic<bool> active{false};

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
            int plot_width = x_right - x_left;

            for (int i = 0; i <= plot_width; i += 5)
            {
                float e = env_func(static_cast<float>(i), v_scale);
                draw_points.push_back(Vector2{ static_cast<float>(i + x_left), static_cast<float>(y_bottom) - e });
            }
        }

        void move_envelope_line(Vector2 mouse_pos)
        {
            float attack_target_line = static_cast<float>(y_bottom) - v_scale * attack_target;
            float decay_target_line  = static_cast<float>(y_bottom) - v_scale * decay_target;
            float attack_end_line = static_cast<float>(x_left) + attack_end;
            float decay_end_line = static_cast<float>(x_left) + decay_end;
            float release_end_line = static_cast<float>(x_left) + release_end;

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

            float top_limit    = static_cast<float>(y_bottom) - (1.2f * v_scale);
            float bottom_limit = static_cast<float>(y_bottom);
            float left_x = static_cast<float>(x_left);
            float right_x = static_cast<float>(x_right);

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
                attack_target = (bottom_limit - new_y) / v_scale;
            }
            else if (active_drag == DragTarget::DECAY_Y)
            {
                float min_y = allow_crossing ? top_limit : (attack_target_line + 1.0f);
                float new_y = std::clamp(mouse_pos.y, min_y, bottom_limit);
                decay_target = (bottom_limit - new_y) / v_scale;
            }
            else if (active_drag == DragTarget::ATTACK_X)
            {
                if (ctrl_held)
                {
                    float new_x = std::clamp(mouse_pos.x, left_x + 1.0f, decay_end_line - 1.0f);
                    attack_time = (2.0f * (new_x - left_x)) / (draw_scale * LN_1000);
                    decay_time  = (5.0f * (decay_end_line - new_x)) / (draw_scale * LN_1000);
                }
                else 
                {
                    float tail_width = release_end_line - attack_end_line;
                    float max_x = std::max(left_x + 1.0f, (right_x - 1.0f) - tail_width);
                    float new_x = std::clamp(mouse_pos.x, left_x + 1.0f, max_x);
                    attack_time = (2.0f * (new_x - left_x)) / (draw_scale * LN_1000);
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
                    float max_x = std::max(attack_end_line + 1.0f, (right_x - 1.0f) - release_width);
                    float new_x = std::clamp(mouse_pos.x, attack_end_line + 1.0f, max_x);
                    decay_time = (5.0f * (new_x - attack_end_line)) / (draw_scale * LN_1000);
                }
                
            }
            else if (active_drag == DragTarget::RELEASE_X)
            {
                float new_x = std::clamp(mouse_pos.x, decay_end_line + 1.0f, right_x - 1.0f);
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
            DrawLineV({x_left, y_bottom - (v_scale * attack_target)}, {x_right, y_bottom - (v_scale * attack_target)}, WHITE);
            DrawLineV({x_left, y_bottom - (v_scale * decay_target)}, {x_right, y_bottom - (v_scale * decay_target)}, WHITE);

            DrawLineV({x_left + (attack_end), y_top}, {x_left + (attack_end), y_bottom}, WHITE);
            DrawLineV({x_left + (decay_end), y_top}, {x_left + (decay_end), y_bottom}, WHITE);
            DrawLineV({x_left + (release_end), y_top}, {x_left + (release_end), y_bottom}, WHITE);

            DrawLineStrip(draw_points.data(), draw_points.size(), BLUE);
        }
};

class LFO{
    private:
        void init_ui()
        {
            amp_slider.emplace(Vector2{50.0f, 215.5f}, Vector2{50.0f, 15.5f}, 0.0f, 1.0f);
            phase_slider.emplace(Vector2{100.0f, 215.5f}, Vector2{100.0f, 15.5f}, 0.0f, 360.0f);
            freq_textbox.emplace(Rectangle{160.0f, 50.0f, 40.0f, 12.0f}, frequency.load(), 0.001f, 20000.0f);
        }

    public:
        std::atomic<float> frequency;
        std::atomic<float> amplitude;
        std::atomic<bool> active{false};

        std::optional<ContinuousSlider> amp_slider;
        std::optional<ContinuousSlider> phase_slider;
        std::optional<TextBox> freq_textbox;
        
        double phase = 0.0;
        std::atomic<float> phase_offset{0.0f};

        LFO(float freq = 1.0f, float amp = 0.0f, float offset_deg = 0.0f) : 
        frequency(freq), 
        amplitude(amp), 
        phase_offset(offset_deg)
        {
            init_ui();
        }

        // Copy constructor
        LFO(const LFO& other) : 
        frequency(other.frequency.load()),
        amplitude(other.amplitude.load()),
        phase_offset(other.phase_offset.load()),
        active(other.active.load())
        {
            init_ui();
        }

        float step(double sample_rate, float amplitude, float frequency)
        {
            if (!active.load()) return 0.0f;

            double offset_rad = static_cast<double>(phase_offset.load()) * (M_PI / 180.0);
            float out = static_cast<float>(std::sin(phase + offset_rad)) * amplitude;

            phase += (2.0 * M_PI * frequency) / sample_rate;
            if (phase >= 2.0 * M_PI) phase -= 2.0 * M_PI;

            return out;
        }

        void reset()
        {
            phase = 0.0;
        }

        void handle_input(Vector2 cursor_pos)
        {
            if (amp_slider->slide(cursor_pos) || amp_slider->mod_text(cursor_pos))
                amp_slider->update(amplitude);

            if (phase_slider->slide(cursor_pos) || phase_slider->mod_text(cursor_pos))
                phase_slider->update(phase_offset);

            if (freq_textbox->mod_text(cursor_pos))
                freq_textbox->update(frequency);
        }

        void draw_ui()
        {
            amp_slider->draw_slider();
            phase_slider->draw_slider();
            freq_textbox->draw_textbox();   
        }

};

class Note
{
    private:
        Rectangle box;
    
    public:
        std::optional<ContinuousSlider> volume_slider;

        std::optional<Button> power_button;

        std::optional<Button> amp_env_button;
        std::optional<Button> pitch_env_button;
        std::optional<Button> lp_cutoff_env_button;
        
        std::optional<Button> pitch_lfo_button;
        std::optional<Button> lp_cutoff_lfo_button;
        std::optional<Button> amp_lfo_button;

        std::optional<Button> post_toggle;
        
        std::optional<Button> wave_change_button;

        std::optional<TextBox> freq_textbox;
        std::optional<TextBox> low_pass_cutoff_textbox;

        std::optional<Button> sine_btn;
        std::optional<Button> square_btn;
        std::optional<Button> triangle_btn;
        std::optional<Button> saw_btn;

        std::optional<ContinuousSlider> lp_env_depth_slider;

        Note(float freq, std::size_t harmonics, Rectangle rect) : 
        env(1.2f, 0.6f, 0.02f, 0.2f, 0.4f, 48000.0), 
        lp_cutoff_lfo(5.0f, 1.0f), 
        pitch_lfo(5.0f, 1.0f),
        amp_lfo(5.0f, 1.0f),
        n_harmonics(harmonics),
        pitch_env(1.0f, 0.0f, 0.01f, 0.1f, 0.1f, 48000.0),
        lp_cutoff_env(1.0f, 1.0f, 0.01, 0.1f, 0.1f, 48000.0),
        box(rect)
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
            
            Vector2 vol_slider_start = {
                box.x + 25.5f,
                box.y + (400.0f - 15.5f)
            };

            Vector2 vol_slider_end = {
                box.x + 25.5f,
                box.y + (200.0f + 15.5f)
            };  

            volume_slider.emplace(vol_slider_start, vol_slider_end, 0.0f, 1.0f);

            power_button.emplace(Rectangle{box.x, box.y, 100.0f, 50.0f}, true, "On/Off");

            amp_env_button.emplace(Rectangle{box.x, box.y + 150.0f, 50.0f, 50.0f}, true, "Amp Env");
            pitch_env_button.emplace(Rectangle{box.x, box.y + 100.0f, 50.0f, 50.0f}, false, "Pitch\nEnv");
            lp_cutoff_env_button.emplace(Rectangle{box.x, box.y + 50.0f, 50.0f, 50.0f}, false, "LP Env");

            lp_cutoff_lfo_button.emplace(Rectangle{box.x + 50.0f, box.y + 50.0f, 50.0f, 50.0f}, false, "LP LFO");
            pitch_lfo_button.emplace(Rectangle{box.x + 50.0f, box.y + 100.0f, 50.0f, 50.0f}, false, "Pitch\nLFO");
            amp_lfo_button.emplace(Rectangle{box.x + 50.0f, box.y + 150.0f, 50.0f, 50.0f}, false, "Amp LFO");

            post_toggle.emplace(Rectangle{box.x + 50.0f, box.y + 250.0f, 50.0f, 50.0f}, false, "Post\ntoggle");

            freq_textbox.emplace(Rectangle{box.x + 50.0f + 5.0f, box.y + 380.0f, 40.0f, 15.0f}, base_frequency.load(), 20.0f, 20000.0f);
            low_pass_cutoff_textbox.emplace(Rectangle{box.x + 50.0f + 5.0f, box.y + 230.0f, 40.0f, 15.0f}, cutoff_frequency.load(), 20.0f, 20000.0f);

            wave_change_button.emplace(Rectangle{box.x + 50.0f, box.y + 300.0f, 50.0f, 50.0f}, false, "Wave\nType");
            wave_change_button->no_indicator = true;

            sine_btn.emplace(Rectangle{100.0f, 150.0f, 120.0f, 60.0f}, false, "Sine");
            square_btn.emplace(Rectangle{240.0f, 150.0f, 120.0f, 60.0f}, false, "Square");
            triangle_btn.emplace(Rectangle{380.0f, 150.0f, 120.0f, 60.0f}, false, "Triangle");
            saw_btn.emplace(Rectangle{520.0f, 150.0f, 120.0f, 60.0f}, false, "Sawtooth");
            lp_env_depth_slider.emplace(Vector2{100.0f, 480.0f}, Vector2{400.0f, 480.0f}, -6.0f, 6.0f);

            sine_btn->no_indicator = true;
            square_btn->no_indicator = true;
            triangle_btn->no_indicator = true;
            saw_btn->no_indicator = true;

            volume_slider->update(master_volume);

            power_button->update(enabled);

            /* amp_env_button->update(env.active); */
            pitch_env_button->update(pitch_env.active);
            lp_cutoff_env_button->update(lp_cutoff_env.active);

            amp_lfo_button->update(amp_lfo.active);
            pitch_lfo_button->update(pitch_lfo.active);
            lp_cutoff_lfo_button->update(lp_cutoff_lfo.active);

            post_toggle->set(false);
            post_toggle->update(post_enabled);
            freq_textbox->update(base_frequency);
            low_pass_cutoff_textbox->update(cutoff_frequency);
        }

        std::size_t n_harmonics;
        std::atomic<float>master_volume{0.2f};
        std::atomic<float> base_frequency;
        std::array<std::atomic<float>, MAX_HARMONICS> curr_amps{};
        std::array<double, MAX_HARMONICS> phase{};
        std::atomic<float> pitch_env_depth{3.0f};

        std::string curr_wave_type = "sine";

        Envelope env;
        Envelope pitch_env;
        Envelope lp_cutoff_env;

        LFO pitch_lfo;
        LFO lp_cutoff_lfo;
        LFO amp_lfo;

        double lfo_phase = 0.0;
        std::atomic<bool> is_playing = false;
        std::atomic<float> cutoff_frequency{500.0f};
        std::atomic<float> lp_env_depth{4.0f};

        float low_pass_state = 0.0f;
        float freq_mult = 1.0f;
        double const_phase = 0.0;

        std::atomic<bool> enabled{true};
        std::atomic<bool> post_enabled{false};

        void draw_note()
        {
            //volume slider 
            DrawRectangleLines(box.x, box.y + 200.0f, 50.0f, 200.0f, WHITE);
            volume_slider->draw_slider();

            power_button->draw_button();

            //envelope buttons
            amp_env_button->draw_button();
            pitch_env_button->draw_button();
            lp_cutoff_env_button->draw_button();

            //lfo buttons
            lp_cutoff_lfo_button->draw_button();
            pitch_lfo_button->draw_button();
            amp_lfo_button->draw_button();

            DrawText("LP\ncutoff", box.x + 50.0F + 10.0f, box.y + 205.0F, 10, WHITE);
            DrawLineV({box.x + 100.0f, box.y + 200.0f}, {box.x + 100.0f, box.y + 250.0f}, WHITE);
            low_pass_cutoff_textbox->draw_textbox();

            post_toggle->draw_button();

            wave_change_button->draw_button();

            //freq input
            DrawRectangleLines(box.x + 50.0f, box.y + 300.0f, 50.0f, 100.0f, WHITE);
            DrawText("Freq", box.x + 50.0f + 10.0f, box.y + 300.0f + 60.0f, 10, WHITE);
            freq_textbox->draw_textbox();
            
        }

        EditorView check_module_btn(Button& btn, std::atomic<bool>& flag, EditorView target, Vector2 cursor_pos)
        {
            ClickResult res = btn.click(cursor_pos);
            if (res == ClickResult::NORMAL) btn.update(flag);
            if (res == ClickResult::CTRL)   return target;
            return EditorView::MAIN;
        }

        EditorView handle_input(Vector2 cursor_pos)
        {
            if (volume_slider->slide(cursor_pos)) volume_slider->update(master_volume);
            if (power_button->click(cursor_pos) == ClickResult::NORMAL) power_button->update(enabled);
            if (freq_textbox->mod_text(cursor_pos)) freq_textbox->update(base_frequency);
            if (low_pass_cutoff_textbox->mod_text(cursor_pos)) low_pass_cutoff_textbox->update(cutoff_frequency);

            if (auto v = check_module_btn(*amp_env_button,   env.active,       EditorView::AMP_ENV,   cursor_pos); v != EditorView::MAIN) return v;
            if (auto v = check_module_btn(*pitch_env_button, pitch_env.active, EditorView::PITCH_ENV, cursor_pos); v != EditorView::MAIN) return v;
            if (auto v = check_module_btn(*amp_lfo_button,   amp_lfo.active,   EditorView::AMP_LFO,   cursor_pos); v != EditorView::MAIN) return v;
            if (auto v = check_module_btn(*pitch_lfo_button, pitch_lfo.active, EditorView::PITCH_LFO, cursor_pos); v != EditorView::MAIN) return v;     
            if (wave_change_button->click(cursor_pos) != ClickResult::NONE)
            {
                return EditorView::WAVE_SELECT;
            }
       
            
            if (auto v = check_module_btn(*lp_cutoff_env_button, lp_cutoff_env.active, EditorView::LP_ENV, cursor_pos); v != EditorView::MAIN) return v;
            if (auto v = check_module_btn(*lp_cutoff_lfo_button, lp_cutoff_lfo.active, EditorView::LP_LFO, cursor_pos); v != EditorView::MAIN) return v;
            

            return EditorView::MAIN;
        }

        void handle_editor_input(EditorView view, Vector2 cursor_pos)
        {
            switch (view)
            {
                case EditorView::AMP_ENV:   env.move_envelope_line(cursor_pos);           break;
                case EditorView::PITCH_ENV: pitch_env.move_envelope_line(cursor_pos);     break;
                case EditorView::LP_ENV:    
                    lp_cutoff_env.move_envelope_line(cursor_pos);
                    if (lp_env_depth_slider->slide(cursor_pos) || lp_env_depth_slider->mod_text(cursor_pos))
                    {
                        lp_env_depth_slider->update(lp_env_depth);
                    } 
                    break;
                case EditorView::AMP_LFO:   amp_lfo.handle_input(cursor_pos);             break;
                case EditorView::PITCH_LFO: pitch_lfo.handle_input(cursor_pos);           break;
                case EditorView::LP_LFO:    lp_cutoff_lfo.handle_input(cursor_pos);       break;
                case EditorView::WAVE_SELECT:
                    if (sine_btn->click(cursor_pos) != ClickResult::NONE)
                    {
                        curr_wave_type = "sine";
                        clear_wave();
                    }
                    if (square_btn->click(cursor_pos) != ClickResult::NONE)   
                    {
                        curr_wave_type = "square";
                        set_square_wave();
                    }
                    if (triangle_btn->click(cursor_pos) != ClickResult::NONE) 
                    {
                        curr_wave_type = "triangle";
                        set_triangle_wave();
                    }
                    if (saw_btn->click(cursor_pos) != ClickResult::NONE)      
                    {
                        curr_wave_type = "sawtooth";
                        set_sawtooth_wave();
                    }
                    break;
                default: break;
            }
        }

        void draw_editor(EditorView view)
        {
            switch (view)
            {
                case EditorView::AMP_ENV:   env.draw_envelope();           break;
                case EditorView::PITCH_ENV: pitch_env.draw_envelope();     break;
                case EditorView::LP_ENV:
                    lp_cutoff_env.draw_envelope();
                    DrawText("LP Env Depth (Octaves)", 100, 440, 16, WHITE);
                    lp_env_depth_slider->draw_slider();
                    break;
                case EditorView::AMP_LFO:   amp_lfo.draw_ui();             break;
                case EditorView::PITCH_LFO: pitch_lfo.draw_ui();           break;
                case EditorView::LP_LFO:    lp_cutoff_lfo.draw_ui();       break;
                case EditorView::WAVE_SELECT:
                    sine_btn->draw_button();
                    square_btn->draw_button();
                    triangle_btn->draw_button();
                    saw_btn->draw_button();
                    DrawText(curr_wave_type.c_str(), 350, 300, 20, WHITE);
                    break;
                default: break;
            }
        }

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

        Note* active_note = nullptr;
        EditorView active_view = EditorView::MAIN;

        std::atomic<std::size_t> n_notes;
        std::vector<Note*> pNotes;

        void add_note(Note* note)
        {
            n_notes.fetch_add(1);
            pNotes.push_back(note); 
        }

        void handle_input(Vector2 cursor_pos)
        {
            if (active_view != EditorView::MAIN && active_note != nullptr)
            {
                if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ESCAPE))
                {
                    active_view = EditorView::MAIN;
                    active_note = nullptr;
                    return;
                }
                active_note->handle_editor_input(active_view, cursor_pos);
                return;
            }

            for (Note* note : pNotes)
            {
                EditorView requested = note->handle_input(cursor_pos);
                if (requested != EditorView::MAIN)
                {
                    active_note = note;
                    active_view = requested;
                    break;
                }
            }
        }

        void draw()
        {
            if (active_view != EditorView::MAIN && active_note != nullptr)
            {
                active_note->draw_editor(active_view);
                return;
            }

            for (Note* note : pNotes)
            {
                note->draw_note();
            }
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

        if (note->enabled)
        {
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

            const float  lp_lfo_depth = note->lp_cutoff_lfo.amplitude.load();  
            const float lp_lfo_freq = note->lp_cutoff_lfo.frequency.load();  
            bool lp_lfo_active = note->lp_cutoff_lfo.active.load();

            const float amp_lfo_depth = note->amp_lfo.amplitude.load();
            const float amp_lfo_freq = note->amp_lfo.frequency.load();
            bool amp_lfo_active = note->amp_lfo.active.load();

            const float pitch_lfo_depth = note->pitch_lfo.amplitude.load();
            const float pitch_lfo_freq  = note->pitch_lfo.frequency.load();
            bool pitch_lfo_active = note->pitch_lfo.active.load();

            bool pitch_env_active = note->pitch_env.active.load();

            const float lp_env_depth = note->lp_env_depth.load();
            bool lp_env_active = note->lp_cutoff_env.active.load();

  

            for (ma_uint32 i = 0; i < frameCount; i++)
            {
                float amp_env = note->env.envelope_step(playing);
                float pitch_env = note->pitch_env.envelope_step(playing);
                float lp_env = note->lp_cutoff_env.envelope_step(playing);

                double current_phase_inc = phase_inc;

                if (amp_env > 0.0f)
                { 
                    const float lp_lfo_val = playing ? note->lp_cutoff_lfo.step(sample_rate, lp_lfo_depth, lp_lfo_freq) : (note->lp_cutoff_lfo.reset(), 0.0f); 
                    const float amp_lfo_val = playing ? note->amp_lfo.step(sample_rate, amp_lfo_depth, amp_lfo_freq) : (note->amp_lfo.reset(), 0.0);
                    const float pitch_lfo_val = playing ? note->pitch_lfo.step(sample_rate, pitch_lfo_depth, pitch_lfo_freq) : (note->pitch_lfo.reset(), 0.0);

                    float pitch_offset_octaves = 0.0f;

                    if (pitch_env_active)
                    {
                        pitch_offset_octaves += (pitch_env - 0.5f) * 2.0f * pitch_env_depth;
                    }

                    if (pitch_lfo_active)
                    {
                        pitch_offset_octaves += pitch_lfo_val * (PITCH_LFO_MAX_SEMITONES / 12.0f);
                    }

                    float current_freq = freq * std::exp2(pitch_offset_octaves);
                    current_phase_inc = two_pi * current_freq / sample_rate;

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
 
                    float amp_mod = (amp_lfo_active) ? 1.0f - 0.5f * (std::clamp(amp_lfo_depth, 0.0f, 1.0f) - amp_lfo_val) : 1.0f;

                    float s = (float)acc * vol * amp_env * amp_mod; 
                    

                    float cutoff_offset_octaves = 0.0f;

                    if (lp_lfo_active)
                    {
                        cutoff_offset_octaves += lp_lfo_val * LFO_OCTAVES;
                    }

                    if (lp_env_active)
                    {
                        cutoff_offset_octaves += lp_env * lp_env_depth;
                    }

                    float cutoff = base_cutoff * std::exp2(cutoff_offset_octaves);
                    cutoff = std::clamp(cutoff, 20.0f, (float)nyquist);
                    float lp_coeff = 1.0f - std::exp(-(float)two_pi * cutoff / (float)sample_rate);

                    note->low_pass_state += (s - note->low_pass_state) * lp_coeff;
                    s = note->low_pass_state;
                    

                    out[i * 2] += s;
                    out[i * 2 + 1] += s;
                }
                else
                {
                    note->lp_cutoff_lfo.reset();
                    note->amp_lfo.reset();
                    note->pitch_lfo.reset();
                }

                phase += current_phase_inc;
                if (phase >= two_pi) phase -= two_pi;
            }

            note->const_phase = phase;
        }  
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

void pitch_env_ctrl_click_handler(void* show_env)
{
   *((bool *)(show_env)) = !(*((bool *)(show_env)));
}


int main()
{   
    Note n(120.0f, 256, {0.0f, 0.0f, 100.0f, 200.0f});

    n.clear_wave();
    n.pitch_env.allow_crossing = true;
    
    n.pitch_env_button->on_ctrl_click = pitch_env_ctrl_click_handler;
    bool show_pitch_env = false;

    std::vector<Note*> notes = {&n};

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

    InitWindow(800, 800, "bruh");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);

    ma_device_start(&device);

    while (!WindowShouldClose())
    {
        Vector2  mouse_pos = GetMousePosition();

        S.handle_input(mouse_pos);

        handle_key(n, KEY_A);

        BeginDrawing();
        ClearBackground(BLACK);

        S.draw();
        

        EndDrawing();
    }

    CloseWindow();
    ma_device_uninit(&device);

    return 0;
}