#include "SettingsPanel.hpp"

#include "ColorProgram.hpp"
#include "GameAudio.hpp"
#include "GameFonts.hpp"
#include "Mode.hpp"
#include "Settings.hpp"
#include "TextRenderer.hpp"
#include "UiDraw.hpp"
#include "gl_errors.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

using namespace UiDraw;

namespace {

// One row per option, label on the left and its control on the right.
const float kRowY[5] = {0.34f, 0.17f, 0.0f, -0.17f, -0.34f};
const float kLabelLeft = -0.80f;
const float kMinusX = 0.22f;
const float kValueX = 0.46f;
const float kPlusX = 0.70f;
const glm::vec2 kSmallHalf(0.055f, 0.055f);
const glm::vec2 kToggleHalf(0.25f, 0.055f);
const float kFooterY = -0.60f;
const glm::vec2 kBackHalf(0.40f, 0.062f);
// In a match the footer holds three buttons side by side.
const float kFooterX[3] = {-0.60f, 0.0f, 0.60f};
const glm::vec2 kFooterHalf(0.27f, 0.062f);

using Control = SettingsPanel::Control;

struct ControlRect {
	Control id;
	glm::vec2 center;
	glm::vec2 half;
};

std::vector< ControlRect > controls(bool in_match) {
	std::vector< ControlRect > out = {
		{Control::MusicDown, glm::vec2(kMinusX, kRowY[0]), kSmallHalf},
		{Control::MusicUp, glm::vec2(kPlusX, kRowY[0]), kSmallHalf},
		{Control::SfxDown, glm::vec2(kMinusX, kRowY[1]), kSmallHalf},
		{Control::SfxUp, glm::vec2(kPlusX, kRowY[1]), kSmallHalf},
		{Control::Fullscreen, glm::vec2(kValueX, kRowY[2]), kToggleHalf},
		{Control::Film, glm::vec2(kValueX, kRowY[3]), kToggleHalf},
		{Control::Speed, glm::vec2(kValueX, kRowY[4]), kToggleHalf},
	};
	if (in_match) {
		out.push_back({Control::Title, glm::vec2(kFooterX[0], kFooterY), kFooterHalf});
		out.push_back({Control::Restart, glm::vec2(kFooterX[1], kFooterY), kFooterHalf});
		out.push_back({Control::Back, glm::vec2(kFooterX[2], kFooterY), kFooterHalf});
	} else {
		out.push_back({Control::Back, glm::vec2(0.0f, kFooterY), kBackHalf});
	}
	return out;
}

bool control_is_on(Control control) {
	if (control == Control::Fullscreen) return Settings::fullscreen;
	if (control == Control::Film) return Settings::film_effect;
	if (control == Control::Speed) return Settings::game_speed > 1.5f;
	return false;
}

// Switched-on toggles and RESTART get the red fill with cream text.
bool control_is_red(Control control) {
	return control == Control::Restart || control_is_on(control);
}

std::string percent(float value) {
	return std::to_string(int(std::lround(value * 100.0f))) + "%";
}

} // namespace

SettingsPanel::SettingsPanel() {
	float mx = 0.0f, my = 0.0f;
	SDL_GetMouseState(&mx, &my);
	mouse_ = glm::vec2(mx, my);

	glGenBuffers(1, &vbo_);
	glGenVertexArrays(1, &vao_);
	glBindVertexArray(vao_);
	glBindBuffer(GL_ARRAY_BUFFER, vbo_);
	glVertexAttribPointer(color_program->Position_vec4, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (GLbyte *)0 + offsetof(Vertex, Position));
	glEnableVertexAttribArray(color_program->Position_vec4);
	glVertexAttribPointer(color_program->Color_vec4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), (GLbyte *)0 + offsetof(Vertex, Color));
	glEnableVertexAttribArray(color_program->Color_vec4);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindVertexArray(0);
	GL_ERRORS();
}

SettingsPanel::~SettingsPanel() {
	if (vao_ != 0) glDeleteVertexArrays(1, &vao_);
	if (vbo_ != 0) glDeleteBuffers(1, &vbo_);
	vao_ = vbo_ = 0;
}

void SettingsPanel::open(bool in_match) {
	open_ = true;
	in_match_ = in_match;
	request_ = Request::None;
	pressing_ = Control::None;
	hover_ = control_at(mouse_ui());
}

SettingsPanel::Request SettingsPanel::take_request() {
	Request out = request_;
	request_ = Request::None;
	return out;
}

void SettingsPanel::close() {
	open_ = false;
	hover_ = Control::None;
	pressing_ = Control::None;
}

float SettingsPanel::aspect() const {
	if (drawable_size_.y == 0) return 1.0f;
	return float(drawable_size_.x) / float(drawable_size_.y);
}

glm::vec2 SettingsPanel::mouse_ui() const {
	if (window_size_.x == 0 || window_size_.y == 0) return glm::vec2(1e6f);
	return glm::vec2(
		(mouse_.x / float(window_size_.x) * 2.0f - 1.0f) * aspect(),
		1.0f - mouse_.y / float(window_size_.y) * 2.0f
	);
}

SettingsPanel::Control SettingsPanel::control_at(glm::vec2 ui) const {
	if (!open_) return Control::None;
	for (ControlRect const &rect : controls(in_match_)) {
		glm::vec2 d = glm::abs(ui - rect.center);
		if (d.x <= rect.half.x && d.y <= rect.half.y) return rect.id;
	}
	return Control::None;
}

void SettingsPanel::apply(Control control) {
	// Volumes move in 10% steps; rounding keeps repeated steps from drifting off the grid.
	auto step = [](float &value, float delta) {
		value = std::clamp(std::round((value + delta) * 10.0f) / 10.0f, 0.0f, 1.0f);
	};
	switch (control) {
		case Control::MusicDown: step(Settings::music_volume, -0.1f); GameAudio::refresh_music_volume(); break;
		case Control::MusicUp: step(Settings::music_volume, 0.1f); GameAudio::refresh_music_volume(); break;
		case Control::SfxDown: step(Settings::sfx_volume, -0.1f); break;
		case Control::SfxUp: step(Settings::sfx_volume, 0.1f); break;
		case Control::Fullscreen:
			Settings::fullscreen = !Settings::fullscreen;
			SDL_SetWindowFullscreen(Mode::window, Settings::fullscreen);
			break;
		case Control::Film: Settings::film_effect = !Settings::film_effect; break;
		case Control::Speed: Settings::game_speed = (Settings::game_speed > 1.5f ? 1.0f : 2.0f); break;
		case Control::Title:
		case Control::Restart:
			close();
			request_ = (control == Control::Title ? Request::Title : Request::Restart);
			GameAudio::play(GameAudio::Sfx::UiConfirm);
			return;
		case Control::Back: close(); break;
		case Control::None: return;
	}
	// Played after the change, so adjusting the effects volume previews the new level.
	GameAudio::play(GameAudio::Sfx::UiClick);
}

bool SettingsPanel::handle_event(SDL_Event const &evt, glm::uvec2 const &window_size) {
	window_size_ = window_size;
	// Track the pointer even while closed so hover is right the moment the panel opens.
	if (evt.type == SDL_EVENT_MOUSE_MOTION) mouse_ = glm::vec2(evt.motion.x, evt.motion.y);
	if (!open_) return false;

	if (evt.type == SDL_EVENT_MOUSE_MOTION) return true;
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
		mouse_ = glm::vec2(evt.button.x, evt.button.y);
		if (evt.button.button == SDL_BUTTON_LEFT) pressing_ = control_at(mouse_ui());
		return true;
	}
	// Act on release, and only if it lands on the control the press started on.
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_UP) {
		mouse_ = glm::vec2(evt.button.x, evt.button.y);
		if (evt.button.button == SDL_BUTTON_LEFT) {
			Control released = control_at(mouse_ui());
			if (released != Control::None && released == pressing_) apply(released);
			pressing_ = Control::None;
		}
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_WHEEL) return true;
	if (evt.type == SDL_EVENT_KEY_DOWN) {
		if (evt.key.key == SDLK_ESCAPE) apply(Control::Back);
		return true;
	}
	return false;
}

void SettingsPanel::update() {
	Control was = hover_;
	hover_ = control_at(mouse_ui());
	if (hover_ != was && hover_ != Control::None) GameAudio::play(GameAudio::Sfx::UiHover);
}

void SettingsPanel::draw(glm::uvec2 const &drawable_size) {
	drawable_size_ = drawable_size;
	if (!open_ || vao_ == 0) return;

	float asp = aspect();
	glm::mat4 clip_from_ui(
		1.0f / asp, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	);

	glViewport(0, 0, (GLsizei)drawable_size.x, (GLsizei)drawable_size.y);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	auto lift = [&](Control control) {
		if (hover_ != control) return glm::vec2(0.0f);
		return pressing_ == control ? glm::vec2(0.0f, -0.01f) : glm::vec2(0.0f, 0.01f);
	};

	Mesh panel;
	// Dim whatever is behind, then a paper card for the options.
	glm::u8vec4 dim(10, 6, 8, 170);
	tri(panel, glm::vec2(-asp, -1.0f), glm::vec2(asp, -1.0f), glm::vec2(asp, 1.0f), dim);
	tri(panel, glm::vec2(-asp, -1.0f), glm::vec2(asp, 1.0f), glm::vec2(-asp, 1.0f), dim);
	float card_hw = std::min(asp - 0.06f, 0.98f);
	glm::vec2 card_min(-card_hw, -0.80f), card_max(card_hw, 0.80f);
	paint_polygon(panel, round_rect(card_min + glm::vec2(0.02f, -0.02f), card_max + glm::vec2(0.02f, -0.02f), 0.07f, 4), kInk);
	auto card = round_rect(card_min, card_max, 0.07f, 4);
	paint_polygon(panel, card, kPaperLight);
	paint_outline(panel, card, 0.018f, kInk, true);

	for (ControlRect const &rect : controls(in_match_)) {
		bool on = control_is_red(rect.id);
		glm::vec2 up = lift(rect.id);
		auto body = round_rect(rect.center - rect.half + up, rect.center + rect.half + up, 0.035f, 3);
		auto shadow = round_rect(rect.center - rect.half + glm::vec2(0.0f, -0.016f), rect.center + rect.half + glm::vec2(0.0f, -0.016f), 0.035f, 3);
		paint_polygon(panel, shadow, kInk);
		glm::u8vec4 fill = on ? kCherry : kPaperShade;
		glm::u8vec4 fill_hover = on ? kCherryLight : kCream;
		paint_polygon(panel, body, hover_ == rect.id ? fill_hover : fill);
		paint_outline(panel, body, 0.012f, kInk, true);
	}

	glBindBuffer(GL_ARRAY_BUFFER, vbo_);
	glBufferData(GL_ARRAY_BUFFER, panel.size() * sizeof(Vertex), panel.data(), GL_STREAM_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(color_program->program);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip_from_ui));
	glBindVertexArray(vao_);
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)panel.size());
	glBindVertexArray(0);
	glUseProgram(0);

	{
		TextRenderer text(clip_from_ui);
		draw_bold_text(text, *ui_font, "SETTINGS", glm::vec2(0.0f, 0.60f), 0.10f, 0.003f, kInk);

		constexpr float LabelH = 0.055f;
		char const *labels[5] = {"MUSIC VOLUME", "SOUND EFFECTS", "FULLSCREEN", "FILM EFFECT", "GAME SPEED"};
		for (int row = 0; row < 5; ++row) {
			float center_x = kLabelLeft + 0.5f * text_width(*ui_font, labels[row]) * LabelH;
			draw_bold_text(text, *ui_font, labels[row], glm::vec2(center_x, kRowY[row]), LabelH, 0.0015f, kInk);
		}

		draw_bold_text(text, *ui_font, percent(Settings::music_volume), glm::vec2(kValueX, kRowY[0]), LabelH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, percent(Settings::sfx_volume), glm::vec2(kValueX, kRowY[1]), LabelH, 0.0015f, kInk);

		for (ControlRect const &rect : controls(in_match_)) {
			glm::vec2 at = rect.center + lift(rect.id);
			glm::u8vec4 ink = control_is_red(rect.id) ? kCream : kInk;
			switch (rect.id) {
				case Control::MusicDown: case Control::SfxDown: draw_bold_text(text, *ui_font, "-", at, 0.07f, 0.002f, ink); break;
				case Control::MusicUp: case Control::SfxUp: draw_bold_text(text, *ui_font, "+", at, 0.07f, 0.002f, ink); break;
				case Control::Fullscreen: draw_bold_text(text, *ui_font, Settings::fullscreen ? "ON" : "OFF", at, LabelH, 0.0015f, ink); break;
				case Control::Film: draw_bold_text(text, *ui_font, Settings::film_effect ? "ON" : "OFF", at, LabelH, 0.0015f, ink); break;
				case Control::Speed: draw_bold_text(text, *ui_font, Settings::game_speed > 1.5f ? "2x" : "1x", at, LabelH, 0.0015f, ink); break;
				case Control::Title: draw_bold_text(text, *ui_font, "TITLE", at, 0.062f, 0.002f, ink); break;
				case Control::Restart: draw_bold_text(text, *ui_font, "RESTART", at, 0.062f, 0.002f, ink); break;
				case Control::Back: draw_bold_text(text, *ui_font, in_match_ ? "RESUME" : "BACK", at, 0.062f, 0.002f, ink); break;
				case Control::None: break;
			}
		}
	}

	glDisable(GL_BLEND);
	GL_ERRORS();
}
