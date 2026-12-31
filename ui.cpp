#include "ui.hpp"

Vector2 operator-(const Vector2& a, const Vector2& b)
{
    return Vector2{a.x - b.x, a.y - b.y};
}

Vector2 operator+(const Vector2& a, const Vector2& b)
{
    return Vector2{a.x + b.x, a.y + b.y};
}

Vector2 operator*(const Vector2& a, const float& b)
{
    return Vector2{a.x * b, a.y * b};
}

float mag(const Vector2& a)
{
    return (sqrtf(a.x * a.x + a.y * a.y));
}

Vector2 normalize(const Vector2& v)
{
    float magnitude = mag(v);

    if (magnitude == 0.0f)
        return Vector2{0.0f, 0.0f};

    return Vector2{v.x / magnitude, v.y / magnitude};
}

ContinuousSlider::ContinuousSlider(Vector2 start_position, Vector2 end_position, float start_val, float end_val) : start_pos(start_position), end_pos(end_position), start_value(start_val), end_value(end_val){
    Vector2 slider_vec = end_pos - start_pos;
    length = mag(slider_vec);
    
    float div_width = length / 4;

    slider_dir_vec = normalize(slider_vec);

    curr_value = start_val;
    total_val = end_val - start_val;

    cutoff_radius = 1.3f * circle_radius;

    circle_pos = start_pos;

    normal = {-slider_dir_vec.y, slider_dir_vec.x};

    for (int i = 0; i < 5; i++)
    {
        div_positions[i] = start_pos + (slider_dir_vec * i * div_width);
    }

    val_pos = {div_positions[2].x - normal.x * 25, div_positions[2].y - normal.y * 25};

    draw_value = std::format("{:.2f}", curr_value);

    val_box = {
        .x = val_pos.x,
        .y = val_pos.y,
        .width = 30.0f,
        .height = 20.0f
    };
};

void ContinuousSlider::draw_slider()
{
    DrawLineV(start_pos, end_pos, DARKGRAY);

    for (int i = 0; i < 5; i++)
    {
        Vector2 div_start_pos = div_positions[i] - (normal * (div_length/2.0f));
        Vector2 div_end_pos = div_positions[i] + (normal * (div_length/2.0f));



        std::string num = std::format("{}", i * 25);
        DrawText(num.c_str(), div_positions[i].x + normal.x * 10, div_positions[i].y + normal.y * 10, 4, WHITE);

        DrawLineV(div_start_pos, div_end_pos, LIGHTGRAY);
    }

    if (text_box_outline)
    {
        DrawRectangleLines(val_pos.x-4, val_pos.y-2, 28, 14, WHITE);
    }
    DrawText(draw_value.c_str(), val_pos.x, val_pos.y, 7, WHITE);

    DrawCircleV(circle_pos, circle_radius, RED);
}

void ContinuousSlider::update(std::atomic<float>& value)
{
    value.store(curr_value);
}

void ContinuousSlider::update(float& value)
{
    value = curr_value;
}

void ContinuousSlider::update_curr_val()
{
    float slider_val = mag(circle_pos - start_pos) / length;
    curr_value = start_value + (slider_val * total_val);
    std::cout << curr_value << std::endl;
}

int ContinuousSlider::slide(Vector2 cursor_pos)
{
    int slid = 0;

    if (CheckCollisionPointLine(cursor_pos, start_pos, end_pos, static_cast<int>(cutoff_radius)))
    {
        is_dragging = true;
    }

    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
    {
        is_dragging = false;
    }

    if (is_dragging)
    {
        Vector2 rel = cursor_pos - start_pos;
        
        float t = rel.x * slider_dir_vec.x + rel.y * slider_dir_vec.y;
        t = std::clamp(t, 0.0f, length);

        float old_curr_value = curr_value;

        circle_pos = start_pos + (slider_dir_vec * t);
        curr_value = start_value + (t / length) * total_val;

        draw_value = std::format("{:.2f}", curr_value);

        if (old_curr_value != curr_value) slid = 1;
    }

    return slid;
}

int ContinuousSlider::mod_text(Vector2 cursor_pos)
{    
    int modified = 0;
    float old_value = curr_value;

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (CheckCollisionPointRec(cursor_pos, val_box))
        {
            box_captured = true;
            text_box_outline = true;
            draw_value = "";
        }
        else if (box_captured)
        {
            box_captured = false;
            text_box_outline = false;
            draw_value = std::format("{:.2f}", curr_value);
        }

    }

    if (box_captured)
    {
        int key = GetCharPressed();

        while (key > 0)
        {
            bool is_digit = (key >= '0' && key <= '9');
            bool is_dot = (key == '.' && draw_value.find('.') == std::string::npos);
            bool is_minus = (key == '-' && draw_value.empty());

            if (is_digit || is_dot || is_minus)
            {
                draw_value.push_back(static_cast<char>(key));
            }

            key = GetCharPressed();
        }

        if (IsKeyPressed(KEY_BACKSPACE) && !draw_value.empty())
        {
            draw_value.pop_back();
        }

        if (IsKeyPressed(KEY_ENTER))
        {
            try
            {
                float entered_value = std::stof(draw_value);
                curr_value = std::clamp(entered_value, start_value, end_value);

                float t = ((curr_value - start_value) / total_val) * length;
                circle_pos = start_pos + (slider_dir_vec * t);

                modified = 1;
            }
            catch (const std::exception& e)
            {
                std::cout << e.what() << std::endl;
                curr_value = old_value;
            }

            draw_value = std::format("{:.2f}", curr_value);
            box_captured = false;
            text_box_outline = false;
        }
    }
    return modified;
}

TextBox::TextBox(const Rectangle& rect, float init_value, float start_val, float end_val) : val_box(rect), initial_value(init_value), start_value(start_val), end_value(end_val)
{
    curr_value = std::clamp(init_value, start_value, end_value);

    int padding = 4;
    int max_width = static_cast<int>(val_box.width) - padding;
    int draw_font_size = static_cast<int>(val_box.height) - padding;

    while (draw_font_size > 8 && MeasureText(draw_value.c_str(), draw_font_size) > max_width)
    {
        draw_font_size--;
    }

    font_size = draw_font_size;
    box_captured = false;
    draw_value = std::format("{:.2f}", curr_value);
}

int TextBox::mod_text(Vector2 cursor_pos)
{
    int modified = 0;
    float old_value = curr_value;
    
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (CheckCollisionPointRec(cursor_pos, val_box))
        {
            box_captured = true;
            draw_value = "";
        }
        else if (box_captured)
        {
            box_captured = false;
            draw_value = std::format("{:.2f}", curr_value);
        }
    }

    if (box_captured)
    {
        int key = GetCharPressed();

        while(key > 0)
        {
            bool is_digit = (key >= '0' && key <= '9');
            bool is_dot = (key == '.' && draw_value.find('.') == std::string::npos);
            bool is_minus = (key == '-' && draw_value.empty());

            if (is_digit || is_dot || is_minus)
            {
                draw_value.push_back(static_cast<char>(key));
            }

            key = GetCharPressed();     
        }

        if (IsKeyPressed(KEY_BACKSPACE) && !draw_value.empty())
        {
            draw_value.pop_back();
        }

        if (IsKeyPressed(KEY_ENTER))
        {
            try
            {
                float entered_value = std::stof(draw_value);
                curr_value = std::clamp(entered_value, start_value, end_value);  
                modified = 1;
            }
            catch (const std::exception& e)
            {
                std::cout << e.what() << std::endl;
                curr_value = old_value;
            }

            draw_value = std::format("{:.2f}", curr_value);
            box_captured = false;            
        }
    }

    return modified;
}

void TextBox::update(std::atomic<float>& value)
{
    value.store(curr_value);
}

void TextBox::update(float& value)
{
    value = curr_value;
}

void TextBox::draw_textbox()
{
    DrawRectangleLines(val_box.x, val_box.y, val_box.width + 2, val_box.height + 2, WHITE);
    DrawText(draw_value.c_str(), val_box.x + 1, val_box.y + 1, font_size, WHITE);
}

Button::Button(const Rectangle& rect, bool initial_value, std::string title_val):
box(rect),
initial_state(initial_value),
title(title_val)
{
    font_size = box.height / 8.0f;
    indicator_width = box.width / 10.0f;

    indicator_pos = {
        (box.x + box.width/2.0f) - (indicator_width / 2.0f),
        (box.y + box.height/2.0f) + (box.height/4.0f + (0.25f * indicator_width))
    };
}

void Button::draw_button()
{
    int text_width = MeasureText(title.c_str(), (int)font_size);

    int text_x = static_cast<int>(box.x + (box.width - text_width) / 2.0f);
    int text_y = static_cast<int>(box.y + (box.height * 0.35f) - (font_size / 2.0f));


    DrawRectangleLines(box.x, box.y, box.width, box.height, WHITE);


    DrawText(title.c_str(), text_x, text_y, font_size, WHITE);
    if (!no_indicator)
        DrawRectangleV({indicator_pos.x, indicator_pos.y}, {indicator_width, 0.25f * indicator_width}, (initial_state ? GREEN : RED));
}

/* int Button::click(Vector2 cursor_pos, void* ctrl_click_arg)
{
    if (CheckCollisionPointRec(cursor_pos, box) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (on_ctrl_click != nullptr && IsKeyDown(KEY_LEFT_CONTROL))
        {
            on_ctrl_click(ctrl_click_arg);
            return 1;
        }
        initial_state = !initial_state;
        return 1;
    }
    return 0;
} */

ClickResult Button::click(Vector2 cursor_pos)
{
    if (CheckCollisionPointRec(cursor_pos, box) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL))
        {
            return ClickResult::CTRL; // Don't toggle active state on Ctrl-click
        }
        initial_state = !initial_state;
        return ClickResult::NORMAL;
    }
    return ClickResult::NONE;
}


void Button::update(std::atomic<bool>& value)
{
    value.store(initial_state);
}

void Button::update(bool& value)
{
    value = initial_state;
}

void Button::set(bool value)
{
    initial_state = value;
}
