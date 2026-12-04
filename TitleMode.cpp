#include "TitleMode.hpp"

#include "PlayMode.hpp"
#include "ColorProgram.hpp"
#include "ColorTextureProgram.hpp"
#include "GameAudio.hpp"
#include "GameFonts.hpp"
#include "Settings.hpp"
#include "TextRenderer.hpp"
#include "data_path.hpp"
#include "gl_errors.hpp"
#include "load_save_png.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>

using namespace UiDraw;

namespace {

// Menu buttons stack down the bottom-left corner (all the same size), clear of the title art.
constexpr float kLevel1Y = -0.24f;
constexpr float kLevel2Y = -0.39f;
constexpr float kHowY = -0.54f;
constexpr float kSettingsY = -0.69f;
constexpr float kQuitY = -0.84f;
const glm::vec2 kBackCenter(0.0f, -0.72f);
const glm::vec2 kButtonHalf(0.30f, 0.062f);
// Gap between the left edge of the window and the menu column.
constexpr float kMenuLeftGap = 0.83f;
glm::vec2 menu_center(float aspect, float y) { return glm::vec2(-aspect + kMenuLeftGap + kButtonHalf.x, y); }
// Every button on this screen uses the same label size.
constexpr float kLabelH = 0.068f;
// CREDITS sits alone in the bottom-right corner; same height as the menu buttons so its label fits.
const glm::vec2 kCreditsHalf(0.20f, 0.062f);
glm::vec2 credits_center(float aspect) { return glm::vec2(aspect - 0.26f, -0.91f); }

bool inside_button(glm::vec2 ui, glm::vec2 center, glm::vec2 half = kButtonHalf) {
	glm::vec2 d = glm::abs(ui - center);
	return d.x <= half.x && d.y <= half.y;
}

} // namespace

TitleMode::Portrait TitleMode::load_portrait(std::string const &file) {
	glm::uvec2 size(0);
	std::vector< glm::u8vec4 > pixels;
	load_png(data_path(file), &size, &pixels, LowerLeftOrigin);
	if (size.x == 0 || size.y == 0 || pixels.empty()) {
		throw std::runtime_error("TitleMode: " + file + " is empty");
	}
	int min_x = (int)size.x, min_y = (int)size.y, max_x = -1, max_y = -1;
	for (int y = 0; y < (int)size.y; ++y) {
		for (int x = 0; x < (int)size.x; ++x) {
			if (pixels[(size_t)y * size.x + (size_t)x].a <= 20) continue;
			min_x = std::min(min_x, x);
			min_y = std::min(min_y, y);
			max_x = std::max(max_x, x);
			max_y = std::max(max_y, y);
		}
	}
	if (max_x < min_x || max_y < min_y) {
		throw std::runtime_error("TitleMode: " + file + " has no visible pixels");
	}
	TitleMode::Portrait portrait;
	portrait.uv_min = glm::vec2(float(min_x) / float(size.x), float(min_y) / float(size.y));
	portrait.uv_max = glm::vec2(float(max_x + 1) / float(size.x), float(max_y + 1) / float(size.y));
	portrait.aspect = float(max_x - min_x + 1) / float(max_y - min_y + 1);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glGenTextures(1, &portrait.tex);
	glBindTexture(GL_TEXTURE_2D, portrait.tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, (GLsizei)size.x, (GLsizei)size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	// These are drawn much larger than the source, so keep the full image and sample it directly.
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glBindTexture(GL_TEXTURE_2D, 0);
	return portrait;
}

TitleMode::TitleMode() {
	int w = 0, h = 0;
	SDL_GetWindowSize(Mode::window, &w, &h);
	if (w > 0 && h > 0) window_size_ = glm::uvec2((unsigned)w, (unsigned)h);
	SDL_GetWindowSizeInPixels(Mode::window, &w, &h);
	if (w > 0 && h > 0) drawable_size_ = glm::uvec2((unsigned)w, (unsigned)h);

	GameAudio::play_music(GameAudio::Music::Title);

	float mx = 0.0f, my = 0.0f;
	SDL_GetMouseState(&mx, &my);
	mouse_ = glm::vec2(mx, my);

	glGenBuffers(1, &shapes_vbo_);
	glGenVertexArrays(1, &shapes_vao_);
	glBindVertexArray(shapes_vao_);
	glBindBuffer(GL_ARRAY_BUFFER, shapes_vbo_);
	glVertexAttribPointer(color_program->Position_vec4, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (GLbyte *)0 + offsetof(Vertex, Position));
	glEnableVertexAttribArray(color_program->Position_vec4);
	glVertexAttribPointer(color_program->Color_vec4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), (GLbyte *)0 + offsetof(Vertex, Color));
	glEnableVertexAttribArray(color_program->Color_vec4);

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindVertexArray(0);

	portraits_.push_back(load_portrait("title.png"));

	glGenBuffers(1, &sprite_vbo_);
	glGenVertexArrays(1, &sprite_vao_);
	glBindVertexArray(sprite_vao_);
	glBindBuffer(GL_ARRAY_BUFFER, sprite_vbo_);
	glVertexAttribPointer(color_texture_program->Position_vec4, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)0);
	glEnableVertexAttribArray(color_texture_program->Position_vec4);
	glVertexAttribPointer(color_texture_program->Color_vec4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)sizeof(glm::vec3));
	glEnableVertexAttribArray(color_texture_program->Color_vec4);
	glVertexAttribPointer(color_texture_program->TexCoord_vec2, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)(sizeof(glm::vec3) + sizeof(glm::u8vec4)));
	glEnableVertexAttribArray(color_texture_program->TexCoord_vec2);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	GL_ERRORS();
}

TitleMode::~TitleMode() {
	for (Portrait &portrait : portraits_) {
		if (portrait.tex != 0) glDeleteTextures(1, &portrait.tex);
	}
	if (sprite_vao_ != 0) glDeleteVertexArrays(1, &sprite_vao_);
	if (sprite_vbo_ != 0) glDeleteBuffers(1, &sprite_vbo_);
	if (shapes_vao_ != 0) glDeleteVertexArrays(1, &shapes_vao_);
	if (shapes_vbo_ != 0) glDeleteBuffers(1, &shapes_vbo_);
}

float TitleMode::aspect() const {
	if (drawable_size_.y == 0) return 1.0f;
	return float(drawable_size_.x) / float(drawable_size_.y);
}

glm::vec2 TitleMode::mouse_ui() const {
	if (window_size_.x == 0 || window_size_.y == 0) return glm::vec2(1e6f);
	return glm::vec2(
		(mouse_.x / float(window_size_.x) * 2.0f - 1.0f) * aspect(),
		1.0f - mouse_.y / float(window_size_.y) * 2.0f
	);
}

TitleMode::Button TitleMode::button_at(glm::vec2 ui) const {
	if (settings_.is_open()) return Button::None;
	if (credits_open_) return inside_button(ui, kBackCenter) ? Button::Back : Button::None;
	float asp = aspect();
	if (inside_button(ui, menu_center(asp, kLevel1Y))) return Button::Level1;
	if (inside_button(ui, menu_center(asp, kLevel2Y))) return Button::Level2;
	if (inside_button(ui, menu_center(asp, kHowY))) return Button::How;
	if (inside_button(ui, menu_center(asp, kSettingsY))) return Button::Settings;
	if (inside_button(ui, credits_center(asp), kCreditsHalf)) return Button::Credits;
	if (inside_button(ui, menu_center(asp, kQuitY))) return Button::Quit;
	return Button::None;
}

void TitleMode::quit() {
	// Let main's loop see a normal quit event so it tears down the same way as closing the window.
	SDL_Event evt{};
	evt.type = SDL_EVENT_QUIT;
	SDL_PushEvent(&evt);
}

bool TitleMode::handle_event(SDL_Event const &evt, glm::uvec2 const &window_size) {
	window_size_ = window_size;
	if (evt.type == SDL_EVENT_MOUSE_MOTION) mouse_ = glm::vec2(evt.motion.x, evt.motion.y);
	// The panel gets first look; while open it keeps clicks and keys (Escape closes it, not the game).
	if (settings_.handle_event(evt, window_size)) {
		pressing_ = Button::None;
		return true;
	}
	if (credits_open_ && evt.type == SDL_EVENT_KEY_DOWN) {
		if (evt.key.key == SDLK_ESCAPE) {
			credits_open_ = false;
			hover_ = Button::None;
		}
		pressing_ = Button::None;
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_MOTION) return true;
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_LEFT) {
		mouse_ = glm::vec2(evt.button.x, evt.button.y);
		pressing_ = button_at(mouse_ui());
		return true;
	}
	// Act on release so PlayMode never sees the click that started it.
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_UP && evt.button.button == SDL_BUTTON_LEFT) {
		mouse_ = glm::vec2(evt.button.x, evt.button.y);
		Button released = button_at(mouse_ui());
		if (released != Button::None && released == pressing_) {
			if (released == Button::Level1) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				start_requested_ = true;
				start_level_ = Map::level_1;
			} else if (released == Button::Level2) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				start_requested_ = true;
				start_level_ = Map::level_2;
			} else if (released == Button::How) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				how_requested_ = true;
			} else if (released == Button::Settings) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				settings_.open();
				hover_ = Button::None;
			} else if (released == Button::Credits) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				credits_open_ = true;
				hover_ = Button::None;
			} else if (released == Button::Back) {
				GameAudio::play(GameAudio::Sfx::UiClick);
				credits_open_ = false;
				hover_ = Button::None;
			} else {
				GameAudio::play(GameAudio::Sfx::UiClick);
				quit();
			}
		}
		pressing_ = Button::None;
		return true;
	}
	if (evt.type == SDL_EVENT_KEY_DOWN) {
		if (evt.key.key == SDLK_RETURN || evt.key.key == SDLK_KP_ENTER || evt.key.key == SDLK_SPACE) {
			GameAudio::play(GameAudio::Sfx::UiConfirm);
			start_requested_ = true;
			start_level_ = Map::level_1;
			return true;
		}
		if (evt.key.key == SDLK_ESCAPE) {
			quit();
			return true;
		}
	}
	return false;
}

void TitleMode::update(float elapsed) {
	time_ += elapsed;
	Button was_hovering = hover_;
	hover_ = button_at(mouse_ui());
	if (hover_ != was_hovering && hover_ != Button::None) GameAudio::play(GameAudio::Sfx::UiHover);
	settings_.update();

	if (how_requested_) {
		auto keep_alive = shared_from_this();
		Mode::set_current(std::make_shared< PlayMode >(Map::level_0, true));
		return;
	}
	if (start_requested_) {
		// Keep this mode alive until update() returns; set_current drops the last other reference.
		auto keep_alive = shared_from_this();
		Mode::set_current(std::make_shared< PlayMode >(start_level_));
	}
}

void TitleMode::draw(glm::uvec2 const &drawable_size) {
	drawable_size_ = drawable_size;
	float asp = aspect();
	glm::mat4 clip_from_ui(
		1.0f / asp, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	);

	glClearColor(0.07f, 0.10f, 0.22f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	auto draw_color_mesh = [&](Mesh const &mesh, glm::mat4 const &clip) {
		if (mesh.empty()) return;
		glBindBuffer(GL_ARRAY_BUFFER, shapes_vbo_);
		glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(Vertex), mesh.data(), GL_STREAM_DRAW);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glUseProgram(color_program->program);
		glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip));
		glBindVertexArray(shapes_vao_);
		glDrawArrays(GL_TRIANGLES, 0, (GLsizei)mesh.size());
		glBindVertexArray(0);
		glUseProgram(0);
	};

	// Cover the window with the poster. A wider window crops the top and bottom.
	if (sprite_vao_ != 0 && !portraits_.empty() && portraits_[0].tex != 0) {
		Portrait const &poster = portraits_[0];
		float image_aspect = std::max(poster.aspect, 0.01f);
		float hw = asp;
		float hh = 1.0f;
		if (asp > image_aspect) hh = asp / image_aspect;
		else hw = image_aspect;
		struct SpriteVertex {
			glm::vec3 Position;
			glm::u8vec4 Color;
			glm::vec2 TexCoord;
		};
		glm::u8vec4 white(255, 255, 255, 255);
		SpriteVertex quad[6] = {
			{glm::vec3(-hw, -hh, 0.0f), white, glm::vec2(poster.uv_min.x, poster.uv_min.y)},
			{glm::vec3( hw, -hh, 0.0f), white, glm::vec2(poster.uv_max.x, poster.uv_min.y)},
			{glm::vec3( hw,  hh, 0.0f), white, glm::vec2(poster.uv_max.x, poster.uv_max.y)},
			{glm::vec3(-hw, -hh, 0.0f), white, glm::vec2(poster.uv_min.x, poster.uv_min.y)},
			{glm::vec3( hw,  hh, 0.0f), white, glm::vec2(poster.uv_max.x, poster.uv_max.y)},
			{glm::vec3(-hw,  hh, 0.0f), white, glm::vec2(poster.uv_min.x, poster.uv_max.y)},
		};
		glBindVertexArray(sprite_vao_);
		glBindBuffer(GL_ARRAY_BUFFER, sprite_vbo_);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
		glUseProgram(color_texture_program->program);
		glUniformMatrix4fv(color_texture_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip_from_ui));
		glUniform1f(color_texture_program->SHARPEN_float, 0.35f);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, poster.tex);
		glDrawArrays(GL_TRIANGLES, 0, 6);
		glUniform1f(color_texture_program->SHARPEN_float, 0.0f);
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindVertexArray(0);
		glUseProgram(0);
	}

	// Buttons lift on hover and press down while held.
	auto button_lift = [&](Button button) {
		if (hover_ != button) return glm::vec2(0.0f);
		return pressing_ == button ? glm::vec2(0.0f, -0.012f) : glm::vec2(0.0f, 0.012f);
	};
	if (credits_open_) {
		Mesh credits;
		glm::u8vec4 paper(255, 242, 210, 245);
		paint_polygon(credits, round_rect(glm::vec2(-0.94f, -0.84f), glm::vec2(0.94f, 0.84f), 0.06f, 6), paper);
		draw_color_mesh(credits, clip_from_ui);

		TextRenderer text(clip_from_ui);
		draw_bold_text(text, *title_font, "CREDITS & LICENSES", glm::vec2(0.0f, 0.66f), 0.095f, 0.002f, kCherry);
		constexpr float NamesH = 0.060f;
		constexpr float LineH = 0.054f;
		draw_bold_text(text, *ui_font, "Jose Lima  |  Max Levine  |  Shuning Liu  |  Shangming Zhang", glm::vec2(0.0f, 0.43f), NamesH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Font: Patrick Hand by Patrick Wagesreiter - SIL OFL 1.1", glm::vec2(0.0f, 0.335f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Music: Zane Little Music, DST, and Spring - OpenGameArt.org, CC0", glm::vec2(0.0f, 0.24f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Victory/defeat jingle also includes AntumDeluge - CC0", glm::vec2(0.0f, 0.145f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Interface and impact sounds: Kenney - CC0", glm::vec2(0.0f, 0.05f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Combat sounds: qubodup and aust_paul - CC0", glm::vec2(0.0f, -0.045f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Healing sound: Coghezzi - Freesound.org (CC BY 4.0)", glm::vec2(0.0f, -0.14f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Water pickup: Drip1.wav by acclivity of Freesound.org", glm::vec2(0.0f, -0.235f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "CC BY-NC 4.0 - non-commercial use only", glm::vec2(0.0f, -0.33f), LineH, 0.0015f, kInk);
		draw_bold_text(text, *ui_font, "Full license terms and source links are included with the game.", glm::vec2(0.0f, -0.425f), LineH, 0.0015f, kInk);
		Mesh back;
		paint_button(back, kBackCenter, kButtonHalf, button_lift(Button::Back), hover_ == Button::Back ? kPaperLight : kPaperShade);
		draw_color_mesh(back, clip_from_ui);
		draw_bold_text(text, *ui_font, "BACK", kBackCenter + button_lift(Button::Back), kLabelH, 0.002f, kInk);
	} else if (!settings_.is_open()) {
		Mesh controls;
		glm::vec2 level1_at = menu_center(asp, kLevel1Y);
		glm::vec2 level2_at = menu_center(asp, kLevel2Y);
		glm::vec2 how_at = menu_center(asp, kHowY);
		glm::vec2 settings_at = menu_center(asp, kSettingsY);
		glm::vec2 quit_at = menu_center(asp, kQuitY);
		auto menu_button = [&](Button button, glm::vec2 center, glm::u8vec4 fill, glm::u8vec4 fill_hover) {
			paint_button(controls, center, kButtonHalf, button_lift(button), hover_ == button ? fill_hover : fill);
		};
		menu_button(Button::Level1, level1_at, kCherry, kCherryLight);
		menu_button(Button::Level2, level2_at, kCherry, kCherryLight);
		menu_button(Button::How, how_at, kPaperShade, kPaperLight);
		menu_button(Button::Settings, settings_at, kPaperShade, kPaperLight);
		menu_button(Button::Quit, quit_at, kPaperShade, kPaperLight);
		glm::vec2 credits_at = credits_center(asp);
		paint_button(controls, credits_at, kCreditsHalf, button_lift(Button::Credits), hover_ == Button::Credits ? kPaperLight : kPaperShade);
		draw_color_mesh(controls, clip_from_ui);

		TextRenderer text(clip_from_ui);
		draw_bold_text(text, *ui_font, "LEVEL 1", level1_at + button_lift(Button::Level1), kLabelH, 0.002f, kCream);
		draw_bold_text(text, *ui_font, "LEVEL 2", level2_at + button_lift(Button::Level2), kLabelH, 0.002f, kCream);
		draw_bold_text(text, *ui_font, "HOW TO PLAY", how_at + button_lift(Button::How), kLabelH, 0.002f, kInk);
		draw_bold_text(text, *ui_font, "SETTINGS", settings_at + button_lift(Button::Settings), kLabelH, 0.002f, kInk);
		draw_bold_text(text, *ui_font, "QUIT", quit_at + button_lift(Button::Quit), kLabelH, 0.002f, kInk);
		draw_bold_text(text, *ui_font, "CREDITS", credits_at + button_lift(Button::Credits), kLabelH, 0.002f, kInk);
	}

	settings_.draw(drawable_size);

	glDisable(GL_BLEND);
	GL_ERRORS();
}
