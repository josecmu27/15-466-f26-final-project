#pragma once

/*
 * The settings card (volumes, fullscreen, film effect, game speed) used by both the
 * title screen and a running match. It draws over the whole window in "ui space"
 * (y from -1 to 1, x scaled by the window's aspect).
 *
 * The owner passes every event to handle_event() first. While the panel is open it
 * takes all mouse and key-down input (Escape or BACK closes it); key-ups still pass
 * through so a key held when it opened isn't left stuck down.
 *
 * Opened from a match, the card also has TITLE and RESTART. Those close the panel and
 * leave a request for the owner to pick up with take_request().
 */

#include "GL.hpp"

#include <SDL3/SDL.h>
#include <glm/glm.hpp>

struct SettingsPanel {
	SettingsPanel();
	~SettingsPanel();
	SettingsPanel(SettingsPanel const &) = delete;
	SettingsPanel &operator=(SettingsPanel const &) = delete;

	enum class Control { None, MusicDown, MusicUp, SfxDown, SfxUp, Fullscreen, Film, Speed, Title, Restart, Back };
	enum class Request { None, Title, Restart };

	bool is_open() const { return open_; }
	// in_match adds the TITLE and RESTART buttons, and BACK reads RESUME.
	void open(bool in_match = false);
	void close();
	// What the player asked for with TITLE or RESTART, once; None otherwise.
	Request take_request();

	// Returns true when the panel used the event.
	bool handle_event(SDL_Event const &evt, glm::uvec2 const &window_size);
	// Plays the hover tick when the pointer moves onto a new control.
	void update();
	void draw(glm::uvec2 const &drawable_size);

private:
	bool open_ = false;
	bool in_match_ = false;
	Request request_ = Request::None;
	glm::uvec2 window_size_ = glm::uvec2(1280, 720);
	glm::uvec2 drawable_size_ = glm::uvec2(1280, 720);
	glm::vec2 mouse_ = glm::vec2(0.0f);
	Control hover_ = Control::None;
	Control pressing_ = Control::None;

	float aspect() const;
	glm::vec2 mouse_ui() const;
	Control control_at(glm::vec2 ui) const;
	void apply(Control control);

	GLuint vbo_ = 0;
	GLuint vao_ = 0;
};
