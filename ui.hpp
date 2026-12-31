#pragma once

#include <raylib.h>
#include <cmath>
#include <vector>
#include <iostream>
#include <exception>
#include <atomic>
#include <algorithm>
#include <sstream>
#include <format>
#include <stdexcept>

Vector2 operator-(const Vector2& a, const Vector2& b);
Vector2 operator+(const Vector2& a, const Vector2& b);
Vector2 operator*(const Vector2& a, const float& b);
float mag(const Vector2& a);
Vector2 normalize(const Vector2& v);

enum class ClickResult {
    NONE,
    NORMAL,
    CTRL
};

template <typename T>
class Slider{
    private:
        Vector2 circle_pos;

        Vector2 slider_vec;
        Vector2 slider_dir_vec;

        float div_width;
        std::vector<Vector2> div_positions;
        const std::vector<T> div_values;

        float div_length = 14.0f;
        float circle_radius = 6.0f;

        float hop_cutoff_radius = 7.0f;
        
    public:
        Slider(Vector2 start_pos, Vector2 end_pos, int divisions, const std::vector<T>& div_values) : start_pos(start_pos), end_pos(end_pos), divisions(divisions), div_values(div_values){
            if (divisions != (div_values.size())) 
            {
                std::cout << "slider mismatch";
                exit(1);
            }

            occupied_division = 0;
            circle_pos = start_pos;
            div_positions.resize(divisions);

            slider_vec = end_pos - start_pos; 
            float len = mag(slider_vec);
            slider_dir_vec = normalize(slider_vec);

            div_width = len / float(divisions - 1);


            for (int i = 0; i < divisions; i++)
            {
                Vector2 div_pos = start_pos + (slider_dir_vec * div_width * i);
                div_positions[i] = div_pos;
            }
        };

        Vector2 start_pos;
        Vector2 end_pos;
        
        int divisions;
        int occupied_division; 
        
        int rkey = -1;
        int lkey = -1;

        void draw_slider()
        {
            DrawLineV(start_pos, end_pos, DARKGRAY);

            Vector2 normal = {-slider_dir_vec.y, slider_dir_vec.x};
            for (int i = 0; i < divisions; i++)
            {
                Vector2 div_start_pos = div_positions[i] - (normal * (div_length/2.0f));
                Vector2 div_end_pos = div_positions[i] + (normal * (div_length/2.0f));
                
                char buf[256];
                std::ostringstream oss;
                oss << div_values[i];

                std::snprintf(buf, 256, "%s", oss.str().c_str());
                DrawText(buf, div_positions[i].x - 10, div_positions[i].y - 20, 5, WHITE);
                DrawLineV(div_start_pos, div_end_pos, LIGHTGRAY);
            }

            DrawCircleV(circle_pos, circle_radius, RED);
        }

        int hop(Vector2 cursor_pos)
        {    
            int div_index = occupied_division;

            for (int i = 0; i < divisions; i++)
            {
                if (CheckCollisionPointCircle(cursor_pos, div_positions[i], hop_cutoff_radius) && IsMouseButtonDown(MOUSE_BUTTON_LEFT))
                {
                    div_index = i;
                }
            }

            if (rkey != -1 && IsKeyPressed(rkey) && (div_index + 1 < divisions))
            {
                div_index++;
            }
            else if (lkey != -1 && IsKeyPressed(lkey) && (div_index - 1 >= 0))
            {
                div_index--;
            }
            
            int hopped;
            if (div_index != occupied_division) hopped = 1;
            occupied_division = div_index;
            circle_pos = div_positions[occupied_division];

            return hopped;
        }

        void update(std::atomic<T>& value)
        {
            value.store(div_values[occupied_division]);
        }

        void update(T& value)
        {
            value = div_values[occupied_division];
        }
};

class ContinuousSlider{
    private:
        Vector2 start_pos;
        Vector2 end_pos;
        Vector2 circle_pos;

        Vector2 slider_dir_vec;

        float start_value;
        float end_value;

        Vector2 div_positions[5];

        Vector2 normal;
        Vector2 val_pos;

        float curr_value;
        float total_val;

        float div_length = 14.0f;
        float circle_radius = 6.0f;
        float length;

        float cutoff_radius;

        bool is_dragging;
        bool box_captured = false;
        bool text_box_outline = false;

        std::string draw_value;

        Rectangle val_box;

        void update_curr_val();

    public:
        ContinuousSlider(Vector2 start_position, Vector2 end_position, float start_val, float end_val);

        int slide(Vector2 cursor_pos);

        void draw_slider();
        
        void update(std::atomic<float>& value);
        void update(float& value);

        int mod_text(Vector2 cursor_pos);
};

class TextBox
{
    private:
        Rectangle val_box;
        float initial_value;
        std::string draw_value;
        int font_size;
        bool box_captured;
        float start_value;
        float end_value;

    public:
        TextBox(const Rectangle& rect, float init_value, float start_value, float end_value);
        float curr_value;

        int mod_text(Vector2 cursor_pos);
        void update(std::atomic<float>& value);
        void update(float& value);

        void draw_textbox();
};

class Button
{
    private:
        Rectangle box;
        bool initial_state;
        std::string title;
        float font_size;
        float indicator_width;
        Vector2 indicator_pos;
        
        using ctrl_click_handler = void (*)(void*);
        

    public:
        Button(const Rectangle& rect, bool initial_value, std::string title_val);
        bool no_indicator = false;
        ctrl_click_handler on_ctrl_click = nullptr;
        /* int click(Vector2 cursor_pos, void* ctrl_click_arg=nullptr); */
        void draw_button();
        void update(std::atomic<bool>& value);
        void update(bool& value);
        void set(bool value);
        ClickResult click(Vector2 cursor_pos);
};

