#pragma once

#include "Mode.hpp"
#include "Map.hpp"
#include "Pathfinder.hpp"
#include "SettingsPanel.hpp"
#include "World.hpp"

#include "CharacterAnim.hpp"

#include <glm/glm.hpp>
#include "SpawnDirector.hpp"
#include "Brawler.hpp"
#include "Ranged.hpp"
#include "Healer.hpp"
#include "Flyer.hpp"
#include "Collector.hpp"
#include "DataAssets.hpp"

#include <memory>
#include <string>
#include <vector>

struct PlayMode : Mode {
	explicit PlayMode(char const *level, bool practice = false);
	virtual ~PlayMode();

	virtual bool handle_event(SDL_Event const &, glm::uvec2 const &window_size) override;
	virtual void update(float elapsed) override;
	virtual void draw(glm::uvec2 const &drawable_size) override;

	float time_ = 0.0f;

	glm::uvec2 window_size = glm::uvec2(1280, 720);
	glm::uvec2 drawable_size = glm::uvec2(1280, 720);
	glm::vec2 mouse = glm::vec2(0.0f);
	int hover_col = -1;
	int hover_row = -1;

	glm::vec2 camera = glm::vec2(0.0f);
	bool pan_left = false, pan_right = false, pan_up = false, pan_down = false;
	float max_view_half_h = 11.2f;
	static constexpr float camera_speed = 16.0f;
	void clamp_camera();

	struct RootPiece {
		std::string name;
		GLuint tex = 0;
		glm::vec2 mn = glm::vec2(0.0f);
		glm::vec2 mx = glm::vec2(0.0f);
		bool unlocked = true;

		bool has_button = false;
		glm::vec2 button_px = glm::vec2(0.0f);
		GLuint button_tex = 0;
		glm::vec2 button_uv_min = glm::vec2(0.0f);
		glm::vec2 button_uv_max = glm::vec2(1.0f);
		glm::vec2 icon_half = glm::vec2(0.0f);
	};
	std::vector<RootPiece> roots;
	static constexpr float roots_px_per_unit = 81.0f;
	float upgrade_t = 0.0f;
	int upgrade_hover = -1;
	float base_heal_timer = 0.0f;
	static constexpr float upgrade_button_size = 1.75f;
	static constexpr float upgrade_troop_size = 2.9f;
	void load_roots();
	RootPiece *find_root(std::string const &name);

	glm::mat4 clip_from_world(float aspect) const;
	bool mouse_to_world(glm::vec3 &hit) const;
	void refresh_hover();
	bool pointer_on_slot();
	int hovered_bar_slot() const;
	float map_aspect() const;

	// Drops a cherry brawler at the center of the grass cell under `world`.
	void place_troop(glm::vec2 spawn_pos);
	void load_troop_sprite();
	void load_character(CharacterAnimDesc const &desc);
	// px_scale <= 0 picks a scale that makes this strip 1.7 units tall, and returns that scale.
	float load_frames(std::string const &prefix, int count, GLuint *tex, glm::vec2 &uv_min, glm::vec2 &uv_max, glm::vec2 &half, glm::vec2 &offset, float px_scale);
	void load_sprite_png(std::string const &file, GLuint &tex, glm::vec2 &uv_min, glm::vec2 &uv_max, glm::vec2 &half, float height);
	CharacterAnim const *find_anim(std::string const &troop_name, Team team) const;
	void draw_troops(glm::mat4 const &clip_from_world);
	void draw_sprite(glm::mat4 const &clip, glm::vec2 center, glm::vec2 half, glm::u8vec4 color, GLuint tex, glm::vec2 uv_min, glm::vec2 uv_max);
	void draw_bar();
	float drop_icon_aspect() const;
	void draw_pause_overlay();
	void draw_upgrade_view(glm::mat4 const &clip);
	void draw_unit_stats();
	void draw_match_clock();
	void draw_victory_overlay();
	void draw_defeat_overlay();
	void draw_end_overlay(std::string const &label, glm::u8vec4 color, std::string const &detail = "");

	// Freezes the battle; troops can still be placed while paused.
	bool paused_ = false;

	// World removes a tree when its health runs out.
	std::weak_ptr< Troop > tree_;
	std::weak_ptr< Troop > enemy_tree_;
	bool won_ = false;
	bool lost_ = false;
	// Battle seconds the match has been running. 2x speed counts twice as fast. Pause and the end screen do not add to it.
	float played_seconds_ = 0.0f;
	bool restart_ = false;
	bool to_title_ = false;
	glm::vec2 command_feedback_position_ = glm::vec2(0.0f);
	OrderType command_feedback_type_ = OrderType::None;
	float command_feedback_timer_ = 0.0f;
	// RESTART / TITLE under VICTORY!/DEFEAT! (0 = RESTART, 1 = TITLE, -1 = none).
	int end_hover_ = -1;
	int end_pressed_ = -1;

	// The gear in the top-right corner opens the settings card, which also holds TITLE
	// and RESTART. The battle is frozen while the card is open.
	SettingsPanel settings_;
	bool gear_hover_ = false;
	bool gear_pressed_ = false;
	bool pointer_on_gear(glm::vec2 at) const;
	void draw_gear_button();

	GLuint troop_vbo_ = 0;
	GLuint troop_vao_ = 0;
	std::vector< CharacterAnim > characters_;
	GLuint projectile_tex_ = 0;
	glm::vec2 projectile_uv_min_ = glm::vec2(0.0f);
	glm::vec2 projectile_uv_max_ = glm::vec2(1.0f);
	glm::vec2 projectile_half_ = glm::vec2(0.2f);

	// temp drawing water drop resource
	GLuint water_tex_ = 0;
	glm::vec2 water_uv_min_ = glm::vec2(0.0f);
	glm::vec2 water_uv_max_ = glm::vec2(1.0f);
	glm::vec2 water_half_ = glm::vec2(0.2f);

	GLuint seed_tex_ = 0;
	glm::vec2 seed_uv_min_ = glm::vec2(0.0f);
	glm::vec2 seed_uv_max_ = glm::vec2(1.0f);
	glm::vec2 seed_half_ = glm::vec2(0.2f);

	static constexpr float bar_frac_ = 0.16f;
	static constexpr int cherry_cost_ = 2;
	static constexpr int banana_cost_ = 3;

	bool dragging_ = false;
	bool box_dragging_ = false;
	glm::vec3 box_start_ = glm::vec3(0.0f);
	glm::vec3 box_end_ = glm::vec3(0.0f);
	GLuint bar_vbo_ = 0;
	GLuint bar_vao_ = 0;

	void advance_practice();
	void spawn_practice_enemy();
	void prepare_practice_gather();
	void draw_practice_hints(glm::mat4 const &clip);
	void draw_practice_banner();
	bool practice_button(glm::vec2 cursor, bool &start_game) const;
	void draw_troop_description();
	TroopDataAsset const *asset_for(std::string const &name) const;

	TroopType selected_troop = TroopType::CHERRY_BRAWLER;

	DataAssets base_data;
	DataAssets player_data;
	DataAssets director_data;

	std::unique_ptr<SpawnDirector> spawn_director;

	// Guided practice opened from the title screen.
	// 0..3 are the cherry tasks, 4..5 are the blueberry gather, 6 is the summary.
	bool practice_ = false;
	int lesson_ = 0;
	bool leave_practice_ = false;
	bool start_real_ = false;
	// Staged once when the gather lessons begin, so a delivered drop can raise the counter.
	bool practice_gather_ready_ = false;
	bool practice_saw_carry_ = false;
	int practice_resources_while_carrying_ = 0;

	char const *level_ascii;
	// Summary buttons (0 = PLAY, 1 = TITLE, -1 = none), for the title screen's hover and press look.
	int practice_hover_ = -1;
	int practice_pressed_ = -1;
};
