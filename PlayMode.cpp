#include "PlayMode.hpp"
#include "Ranged.hpp"
#include "TitleMode.hpp"

#include "ColorProgram.hpp"
#include "ColorTextureProgram.hpp"
#include "GameAudio.hpp"
#include "GameFonts.hpp"
#include "Settings.hpp"
#include "TextRenderer.hpp"
#include "UiDraw.hpp"
#include "data_path.hpp"
#include "gl_errors.hpp"
#include "load_save_png.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
#include <limits>
#include <set>
#include <utility>

namespace {

// Flying troops hover above the ground. Their layer uses this raised foot line.
constexpr float flight_altitude = 1.0f;

struct ColorVertex {
	glm::vec3 Position;
	glm::u8vec4 Color;
};

// Rounded rectangle in clip space. rx and ry are separate so a corner stays round on a wide window.
void add_round_rect(std::vector< ColorVertex > &dst, glm::vec2 mn, glm::vec2 mx, float rx, float ry, glm::u8vec4 color) {
	rx = std::min(rx, 0.5f * std::max(0.0f, mx.x - mn.x));
	ry = std::min(ry, 0.5f * std::max(0.0f, mx.y - mn.y));
	if (rx < 1e-5f || ry < 1e-5f) return;
	glm::vec2 c = 0.5f * (mn + mx);
	glm::vec2 centers[4] = {
		glm::vec2(mx.x - rx, mn.y + ry),
		glm::vec2(mx.x - rx, mx.y - ry),
		glm::vec2(mn.x + rx, mx.y - ry),
		glm::vec2(mn.x + rx, mn.y + ry),
	};
	constexpr float tau = 6.2831853f;
	constexpr int segs = 4;
	std::vector< glm::vec2 > pts;
	for (int k = 0; k < 4; ++k) {
		float a0 = -tau / 4.0f + float(k) * tau / 4.0f;
		for (int i = 0; i <= segs; ++i) {
			float a = a0 + float(i) / float(segs) * tau / 4.0f;
			pts.push_back(centers[k] + glm::vec2(std::cos(a) * rx, std::sin(a) * ry));
		}
	}
	for (size_t i = 0; i < pts.size(); ++i) {
		glm::vec2 a = pts[i];
		glm::vec2 b = pts[(i + 1) % pts.size()];
		dst.push_back({glm::vec3(c, 0.0f), color});
		dst.push_back({glm::vec3(a, 0.0f), color});
		dst.push_back({glm::vec3(b, 0.0f), color});
	}
}

// Soft oval tucked under the feet. The sprite is centered on `center`, so the feet sit at the bottom edge.
void add_foot_shadow(std::vector< ColorVertex > &verts, glm::vec2 center, glm::vec2 half, glm::u8vec3 color, float scale = 1.0f) {
	float rx = std::max(half.x * 0.88f, 0.42f) * scale;
	float ry = 0.26f * scale;
	glm::vec2 foot(center.x, center.y - half.y + ry * 0.12f);
	glm::u8vec4 core(color.r, color.g, color.b, 235);
	glm::u8vec4 mid(color.r, color.g, color.b, 180);
	glm::u8vec4 edge(color.r, color.g, color.b, 0);
	constexpr int segs = 18;
	constexpr float inner = 0.62f;
	for (int i = 0; i < segs; ++i) {
		float a0 = float(i) / float(segs) * 6.2831853f;
		float a1 = float(i + 1) / float(segs) * 6.2831853f;
		float c0 = std::cos(a0);
		float s0 = std::sin(a0);
		float c1 = std::cos(a1);
		float s1 = std::sin(a1);
		glm::vec3 p0(foot.x + c0 * rx * inner, foot.y + s0 * ry * inner, 0.0f);
		glm::vec3 p1(foot.x + c1 * rx * inner, foot.y + s1 * ry * inner, 0.0f);
		glm::vec3 q0(foot.x + c0 * rx, foot.y + s0 * ry, 0.0f);
		glm::vec3 q1(foot.x + c1 * rx, foot.y + s1 * ry, 0.0f);
		verts.push_back({glm::vec3(foot.x, foot.y, 0.0f), core});
		verts.push_back({p0, mid});
		verts.push_back({p1, mid});
		verts.push_back({p0, mid});
		verts.push_back({q0, edge});
		verts.push_back({q1, edge});
		verts.push_back({p0, mid});
		verts.push_back({q1, edge});
		verts.push_back({p1, mid});
	}
}

void add_command_ring(std::vector< ColorVertex > &verts, glm::vec2 center, float radius, float thickness, glm::u8vec4 color) {
	constexpr int segs = 32;
	for (int i = 0; i < segs; ++i) {
		float a0 = float(i) / float(segs) * 6.2831853f;
		float a1 = float(i + 1) / float(segs) * 6.2831853f;
		glm::vec2 d0(std::cos(a0), std::sin(a0));
		glm::vec2 d1(std::cos(a1), std::sin(a1));
		glm::vec2 inner0 = center + d0 * (radius - thickness * 0.5f);
		glm::vec2 inner1 = center + d1 * (radius - thickness * 0.5f);
		glm::vec2 outer0 = center + d0 * (radius + thickness * 0.5f);
		glm::vec2 outer1 = center + d1 * (radius + thickness * 0.5f);
		verts.push_back({glm::vec3(inner0, 0.0f), color});
		verts.push_back({glm::vec3(outer0, 0.0f), color});
		verts.push_back({glm::vec3(outer1, 0.0f), color});
		verts.push_back({glm::vec3(inner0, 0.0f), color});
		verts.push_back({glm::vec3(outer1, 0.0f), color});
		verts.push_back({glm::vec3(inner1, 0.0f), color});
	}
}

}

PlayMode::PlayMode(char const *level, bool practice) : practice_(practice) {
	int w = 0, h = 0;
	SDL_GetWindowSize(Mode::window, &w, &h);
	if (w > 0 && h > 0) window_size = glm::uvec2((unsigned)w, (unsigned)h);

	level_ascii = level;

	GameAudio::play_music(GameAudio::Music::Battle);

	float mx = 0.0f, my = 0.0f;
	SDL_GetMouseState(&mx, &my);
	mouse = glm::vec2(mx, my);

	World::get_world()->play_mode = this;
	// Level 2 is the larger map, so the match runs for five minutes instead of three.
	bool level_2 = level_ascii == Map::level_2;
	World::get_world()->match_time_duration = level_2 ? 300.0f : 180.0f;
	World::get_world()->clear();
	World::get_world()->map.load(level_ascii);

	glm::vec2 tree_at = 0.5f * (World::get_world()->map.friendly_base_min() + World::get_world()->map.friendly_base_max());
	auto tree = std::make_shared<Ranged>(tree_at, &player_data.tree, Team::TREE);

	World::get_world()->troops.emplace_back(tree);
	tree_ = tree;

	glm::vec2 enemy_at = 0.5f * (World::get_world()->map.enemy_base_min() + World::get_world()->map.enemy_base_max());
	auto enemy_tree = std::make_shared<Ranged>(enemy_at, &director_data.tree, Team::ENEMY_TREE);
	World::get_world()->troops.emplace_back(enemy_tree);
	enemy_tree_ = enemy_tree;

	load_troop_sprite();
	camera = tree_at;
	clamp_camera();

	load_roots();

	player_data = base_data;
	director_data = base_data;

	// set initial resources amount
	World::get_world()->add_player_resources(10);
	World::get_world()->add_director_resources(10);
	World::get_world()->add_player_seeds(2);
	World::get_world()->add_director_seeds(2);
	World::get_world()->map.place_range = 5.0f;

	spawn_director = std::make_unique<SpawnDirector>(director_data, 15466, level_2 ? 300.0f : 200.0f);
}

PlayMode::~PlayMode() {
	auto release = [](AnimClip &clip) {
		for (GLuint &tex : clip.frames) {
			if (tex != 0) glDeleteTextures(1, &tex);
			tex = 0;
		}
	};
	for (auto &anim : characters_) {
		release(anim.walk);
		release(anim.attack);
		release(anim.carry);
	}
	for (auto &root : roots) {
		if (root.tex != 0) glDeleteTextures(1, &root.tex);
		if (root.button_tex != 0) glDeleteTextures(1, &root.button_tex);
		root.button_tex = 0;
		root.tex = 0;
	}
	if (projectile_tex_ != 0) glDeleteTextures(1, &projectile_tex_);
	projectile_tex_ = 0;

	if (water_tex_ != 0) glDeleteTextures(1, &water_tex_);
	water_tex_ = 0;
	if (seed_tex_ != 0) glDeleteTextures(1, &seed_tex_);
	seed_tex_ = 0;

	if (troop_vao_ != 0) glDeleteVertexArrays(1, &troop_vao_);
	if (troop_vbo_ != 0) glDeleteBuffers(1, &troop_vbo_);
	if (bar_vao_ != 0) glDeleteVertexArrays(1, &bar_vao_);
	if (bar_vbo_ != 0) glDeleteBuffers(1, &bar_vbo_);
	troop_vao_ = troop_vbo_ = 0;
	bar_vao_ = bar_vbo_ = 0;
}

static const float troop_size = 0.7f;

// VICTORY!/DEFEAT!, its detail line and the two buttons under it all sit kEndRaise above where they
// would be centered on the whole window, so the group is centered on the map instead of dipping
// toward the bottom bar. x stays centered. Buttons are in ui space (x scaled by the window's aspect).
static constexpr float kEndRaise = 0.28f;
static const glm::vec2 kEndRestartCenter(-0.36f, -0.42f + kEndRaise);
static const glm::vec2 kEndTitleCenter(0.36f, -0.42f + kEndRaise);
static const glm::vec2 kEndButtonHalf(0.30f, 0.065f);

// 0 = RESTART, 1 = TITLE, -1 = neither.
static int end_button_at(glm::vec2 mouse, glm::uvec2 window) {
	if (window.x == 0 || window.y == 0) return -1;
	float aspect = float(window.x) / float(window.y);
	glm::vec2 ui((mouse.x / float(window.x) * 2.0f - 1.0f) * aspect, 1.0f - mouse.y / float(window.y) * 2.0f);
	glm::vec2 const centers[2] = {kEndRestartCenter, kEndTitleCenter};
	for (int i = 0; i < 2; ++i) {
		glm::vec2 d = glm::abs(ui - centers[i]);
		if (d.x <= kEndButtonHalf.x && d.y <= kEndButtonHalf.y) return i;
	}
	return -1;
}

// The settings gear in the top-right corner of the map, in window pixels (y grows down).
struct GearPlace {
	glm::vec2 center = glm::vec2(0.0f);
	float radius = 0.0f;
};

static GearPlace gear_place(glm::uvec2 window) {
	GearPlace g;
	g.radius = float(window.y) * 0.034f;
	float margin = float(window.y) * 0.022f;
	g.center = glm::vec2(float(window.x) - margin - g.radius, margin + g.radius);
	return g;
}

bool PlayMode::pointer_on_gear(glm::vec2 at) const {
	if (window_size.x == 0 || window_size.y == 0) return false;
	GearPlace g = gear_place(window_size);
	return glm::distance(at, g.center) <= g.radius * 1.1f;
}

static int anim_frame(float time, int frames) {
	if (frames <= 0) return 0;
	int frame = (int)std::floor(time * 12.0f) % frames;
	if (frame < 0) frame += frames;
	return frame;
}

static char const *selected_troop_name(TroopType type) {
	if (type == TroopType::BANANA_RANGED) return "BananaRanged";
	if (type == TroopType::PINEAPPLE_HEALER) return "PineappleHealer";
	if (type == TroopType::ORANGE_FLYER) return "OrangeFlyer";
	if (type == TroopType::BLUEBERRY_COLLECTOR) return "BlueberryCollector";
	
	return "CherryBrawler";
}

static TroopType troop_type_from_name(std::string const &name) {
	if (name == "BananaRanged") return TroopType::BANANA_RANGED;
	if (name == "PineappleHealer") return TroopType::PINEAPPLE_HEALER;
	if (name == "OrangeFlyer") return TroopType::ORANGE_FLYER;
	if (name == "BlueberryCollector") return TroopType::BLUEBERRY_COLLECTOR;
	
	return TroopType::CHERRY_BRAWLER;
}

static bool troop_overlaps(glm::vec2 pos, glm::vec2 mn, glm::vec2 mx) {
	return pos.x - troop_size <= mx.x && pos.x + troop_size >= mn.x && pos.y - troop_size <= mx.y && pos.y + troop_size >= mn.y;
}

bool PlayMode::handle_event(SDL_Event const &evt, glm::uvec2 const &window_size_) {
	window_size = window_size_;
	// While the settings card is open it takes clicks and key presses (Escape closes it).
	// Key releases still come through, so a held pan key doesn't get stuck.
	if (evt.type == SDL_EVENT_MOUSE_MOTION) mouse = glm::vec2(evt.motion.x, evt.motion.y);
	if (settings_.handle_event(evt, window_size)) return true;
	if (evt.type == SDL_EVENT_KEY_DOWN) {
		switch(evt.key.scancode) {
			case SDL_SCANCODE_W:
				pan_up = true;
				return true;
			case SDL_SCANCODE_A:
				pan_left = true;
				return true;
			case SDL_SCANCODE_S:
				pan_down = true;
				return true;
			case SDL_SCANCODE_D:
				pan_right = true;
				return true;
			default: break;
		}
	}
	if (evt.type == SDL_EVENT_KEY_UP) {
		switch(evt.key.scancode) {
			case SDL_SCANCODE_W:
				pan_up = false;
				return true;
			case SDL_SCANCODE_A:
				pan_left = false;
				return true;
			case SDL_SCANCODE_S:
				pan_down = false;
				return true;
			case SDL_SCANCODE_D:
				pan_right = false;
				return true;
			default: break;
		}
	}
	if (evt.type == SDL_EVENT_KEY_DOWN && evt.key.key == SDLK_ESCAPE && practice_) {
		leave_practice_ = true;
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_LEFT && practice_) {
		mouse = glm::vec2(evt.button.x, evt.button.y);
		bool start_game = false;
		if (practice_button(mouse, start_game)) {
			practice_pressed_ = start_game ? 0 : 1;
			return true;
		}
	}
	if (evt.type == SDL_EVENT_MOUSE_MOTION) {
		mouse = glm::vec2(evt.motion.x, evt.motion.y);
		if (box_dragging_) mouse_to_world(box_end_);
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_LEFT) {
		glm::vec2 at(evt.button.x, evt.button.y);
		if (pointer_on_gear(at)) {
			mouse = at;
			gear_pressed_ = true;
			return true;
		}
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_UP && evt.button.button == SDL_BUTTON_LEFT && gear_pressed_) {
		mouse = glm::vec2(evt.button.x, evt.button.y);
		if (pointer_on_gear(mouse)) {
			GameAudio::play(GameAudio::Sfx::UiConfirm);
			settings_.open(true);
		}
		gear_pressed_ = false;
		dragging_ = false;
		box_dragging_ = false;
		return true;
	}
	if (won_ || lost_) {
		if (evt.type == SDL_EVENT_KEY_DOWN && (evt.key.key == SDLK_RETURN || evt.key.key == SDLK_R)) {
			restart_ = true;
			return true;
		}
		if ((evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN || evt.type == SDL_EVENT_MOUSE_BUTTON_UP)
			&& evt.button.button == SDL_BUTTON_LEFT) {
			mouse = glm::vec2(evt.button.x, evt.button.y);
			int button = end_button_at(mouse, window_size);
			if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
				end_pressed_ = button;
			} else {
				// Only a release on the same button the press started on counts.
				if (button >= 0 && button == end_pressed_) {
					GameAudio::play(GameAudio::Sfx::UiConfirm);
					if (button == 0) restart_ = true;
					else to_title_ = true;
				}
				end_pressed_ = -1;
			}
			return true;
		}
		return false;
	}
	if (paused_ && evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_LEFT) {
		int i = upgrade_hover;
		if (i >= 0 && ! roots[i].unlocked) {
			std::string const &name = roots[i].name;
			bool ready = false;
			if (name[0] == 'c' || name[0] == 'h') {
				if (name[1] == '1' || roots[i - 1].unlocked)
					ready = true;
			} else {
				ready = true;
			}
			if (ready && World::get_world()->get_player_seeds() >= 1) {
				World::get_world()->subtract_player_seeds(1);
				roots[i].unlocked = true;
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				TroopDataAsset *troop = nullptr;
				switch (name[0]) {
					case 'b': troop = &player_data.cherry; break;
					case 'd': troop = &player_data.banana; break;
					case 'e': troop = &player_data.pineapple; break;
					case 'f': troop = &player_data.orange; break;
					case 'g': troop = &player_data.blueberry; break;
				}
				if (troop) {
					if (name[1] == '1') {
						if (name[0] == 'g') player_data.blueberry.pickup_radius *= troop->pickup_upgrade;
						else troop->attack_damage *= troop->damage_upgrade;
					}
					if (name[1] == '2') troop->movement_speed *= troop->speed_upgrade;
					if (name[1] == '3') troop->max_health *= troop->health_upgrade;
				}
				if (name[0] == 'c') {
					Map &map = World::get_world()->map;
					map.place_range += map.place_range_upgrade;
				}
				if (name[0] == 'h') player_data.tree.base_heal += player_data.tree.base_heal_upgrade;
			}
		}
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_LEFT) {
		mouse = glm::vec2(evt.button.x, evt.button.y);
		dragging_ = pointer_on_slot();
		box_dragging_ = !dragging_ && mouse_to_world(box_start_);
		box_end_ = box_start_;
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_UP && evt.button.button == SDL_BUTTON_LEFT) {
		mouse = glm::vec2(evt.button.x, evt.button.y);
		if (practice_) {
			bool start_game = false;
			practice_pressed_ = -1;
			if (practice_button(mouse, start_game)) {
				GameAudio::play(GameAudio::Sfx::UiConfirm);
				if (start_game) start_real_ = true;
				else leave_practice_ = true;
				dragging_ = false;
				box_dragging_ = false;
				return true;
			}
		}
		if (dragging_) {
			// place_troop only spends resources when it actually places, so that tells us which sound to play.
			int resources_before = World::get_world()->get_player_resources();
			glm::vec3 hit;
			if (mouse_to_world(hit)) place_troop(glm::vec2(hit));
			GameAudio::play(World::get_world()->get_player_resources() < resources_before ? GameAudio::Sfx::Place : GameAudio::Sfx::PlaceFail);
		}
		if (box_dragging_) {
			glm::vec2 mn = (glm::min(glm::vec2(box_start_), glm::vec2(box_end_)));
			glm::vec2 mx = (glm::max(glm::vec2(box_start_), glm::vec2(box_end_)));

			bool any_selected = false;
			for (auto const &troop : World::get_world()->troops) {
				troop->set_selected(false);
				if (troop->get_team() != Team::BLUE) continue;
				glm::vec2 pos = troop->get_position();
				bool selected = troop_overlaps(pos, mn, mx);
				troop->set_selected(selected);
				if (selected) any_selected = true;
			}
			if (any_selected) GameAudio::play(GameAudio::Sfx::SelectUnits);
		}
		dragging_ = false;
		box_dragging_ = false;
		return true;
	}
	if (evt.type == SDL_EVENT_MOUSE_BUTTON_DOWN && evt.button.button == SDL_BUTTON_RIGHT) {
		mouse = glm::vec2(evt.button.x, evt.button.y);
		World *world = World::get_world();
		glm::vec3 hit;
		if (mouse_to_world(hit)) {
			glm::vec2 click = glm::vec2(hit);
			int command_count = 0;
			for (auto &troop : world->troops) {
				if (troop->is_selected()) command_count++;
			}
			if (command_count == 0) {
				// In the tutorial, say why nothing happened; the banner also asks for a selection.
				if (practice_) GameAudio::play(GameAudio::Sfx::PlaceFail);
				return true;
			}
			std::shared_ptr<Troop> target;
			float best = std::numeric_limits<float>::infinity();
			for (auto &troop : world->troops) {
				if (troop->is_dead()) continue;
				glm::vec2 pos = troop->get_position();
				if (troop->get_team() == Team::RED) {
					float dist = glm::distance(pos, click);
					if (troop_overlaps(pos, click, click) && dist < best) {
						best = dist;
						target = troop;
					}
				}
			}

			Order order;
			if (target) {
				order.type = OrderType::Attack;
				order.attack_target = target;
			} else {
				int row = 0;
				int col = 0;
				if (!world->map.world_to_cell(hit, col, row)) return true;
				if (!world->map.is_walkable(col, row)) return true;
				order.type = OrderType::Move;
				order.move_target = click;
				order.arrive_radius = 0.2f;
			}
			for (auto &troop : world->troops) {
				if (troop->is_selected()) {
					troop->give_order(order);
				}
			}
			command_feedback_position_ = target ? target->get_position() : click;
			command_feedback_type_ = order.type;
			command_feedback_timer_ = 0.75f;
			GameAudio::play(GameAudio::Sfx::Order);
		}
		return true;
	}
	if (evt.type == SDL_EVENT_KEY_DOWN && evt.key.key == SDLK_SPACE) {
		paused_ = !paused_;
		GameAudio::play(paused_ ? GameAudio::Sfx::Pause : GameAudio::Sfx::Resume);
		GameAudio::set_music_level(paused_ ? 0.35f : 1.0f);
		return true;
	}
	return false;
}

void PlayMode::update(float elapsed) {
	bool gear_hover = !settings_.is_open() && pointer_on_gear(mouse);
	if (gear_hover && !gear_hover_) GameAudio::play(GameAudio::Sfx::UiHover);
	gear_hover_ = gear_hover;
	int end_hover = ((won_ || lost_) && !settings_.is_open()) ? end_button_at(mouse, window_size) : -1;
	if (end_hover != end_hover_ && end_hover >= 0) GameAudio::play(GameAudio::Sfx::UiHover);
	end_hover_ = end_hover;
	settings_.update();
	switch (settings_.take_request()) {
		case SettingsPanel::Request::Title: to_title_ = true; break;
		case SettingsPanel::Request::Restart: restart_ = true; break;
		case SettingsPanel::Request::None: break;
	}

	if (to_title_) {
		auto keep_alive = shared_from_this();
		Mode::set_current(std::make_shared< TitleMode >());
		return;
	}
	if (restart_) {
		auto keep_alive = shared_from_this();
		Mode::set_current(std::make_shared< PlayMode >(level_ascii, practice_));
		return;
	}

	float upgrade_d = paused_ ? 1.0f : -1.0f;
	upgrade_t = std::clamp(upgrade_t + elapsed * 3.0f * upgrade_d, 0.0f, 1.0f);

	int hover = -1;
	glm::vec3 hit;
	if (paused_ && upgrade_t >= 1.0f && mouse_to_world(hit)) {
		glm::vec2 tree = World::get_world()->map.base_center(false);
		float tree_top = tree.y + World::get_world()->map.base_half().y;
		glm::vec2 img_bl(tree.x - 1920.0f / roots_px_per_unit, tree_top - 1620.0f / roots_px_per_unit);
		for (size_t i = 0; i < roots.size(); i++) {
			if (roots[i].has_button) {
				if (glm::distance(glm::vec2(hit), img_bl + roots[i].button_px) <= roots[i].icon_half.y) hover = int(i);
			}
		}
		upgrade_hover = hover;
	}

	if (settings_.is_open()) return;

	if (pan_left) camera.x -= elapsed * camera_speed;
	if (pan_right) camera.x += elapsed * camera_speed;
	if (pan_up) camera.y += elapsed * camera_speed;
	if (pan_down) camera.y -= elapsed * camera_speed;
	clamp_camera();
	if (box_dragging_) mouse_to_world(box_end_);

	if (practice_) {
		// Leaving is checked before pausing so Escape still works while paused.
		if (leave_practice_ || start_real_) {
			auto keep_alive = shared_from_this();
			if (start_real_) Mode::set_current(std::make_shared< PlayMode >(Map::level_1));
			else Mode::set_current(std::make_shared< TitleMode >());
			return;
		}
		bool start_game = false;
		int hover = practice_button(mouse, start_game) ? (start_game ? 0 : 1) : -1;
		if (hover != practice_hover_ && hover != -1) GameAudio::play(GameAudio::Sfx::UiHover);
		practice_hover_ = hover;
		if (paused_) return;
		time_ += elapsed;
		advance_practice();
		World::get_world()->update(elapsed);
		return;
	}

	if (paused_ || won_ || lost_) return;

	// The clock follows the battle, so 2x speed advances it twice as fast.
	float battle_elapsed = elapsed * Settings::game_speed;
	played_seconds_ += battle_elapsed;
	command_feedback_timer_ = std::max(0.0f, command_feedback_timer_ - battle_elapsed);

	time_ += battle_elapsed;

	World::get_world()->update(battle_elapsed);
	spawn_director->update(battle_elapsed);

	base_heal_timer += battle_elapsed;
	if (base_heal_timer >= 1.0f) {
		base_heal_timer -= 1.0f;
		auto tree = tree_.lock();
		if (tree && !tree->is_dead()) tree->heal(tree->get_data_asset()->base_heal);
		auto enemy_tree = enemy_tree_.lock();
		if (enemy_tree && !enemy_tree->is_dead()) enemy_tree->heal(enemy_tree->get_data_asset()->base_heal);
	}

	if (enemy_tree_.expired()) {
		won_ = true;
		GameAudio::play_jingle(GameAudio::Jingle::Victory);
		dragging_ = false;
		box_dragging_ = false;
		return;
	}
	if (tree_.expired()) {
		lost_ = true;
		GameAudio::play_jingle(GameAudio::Jingle::Defeat);
		dragging_ = false;
		box_dragging_ = false;
		return;
	}
}

void PlayMode::draw(glm::uvec2 const &drawable_size_) {
	drawable_size = drawable_size_;
	glClearColor(0.20f, 0.11f, 0.08f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_DEPTH_TEST);

	int bar_px = (int)std::lround(float(drawable_size.y) * bar_frac_);
	bar_px = std::clamp(bar_px, 0, (int)drawable_size.y - 1);
	glViewport(0, bar_px, (GLsizei)drawable_size.x, (GLsizei)(drawable_size.y - bar_px));

	glm::mat4 clip = clip_from_world(map_aspect());
	refresh_hover();
	World::get_world()->map.draw(clip, time_, hover_col, hover_row, {});
	draw_troops(clip);
	if (practice_) draw_practice_hints(clip);
	if (Settings::film_effect) World::get_world()->map.draw_film(glm::mat4(1.0f), time_);
	if (upgrade_t > 0.0f) draw_upgrade_view(clip);
	if (paused_) draw_pause_overlay();
	if (dragging_ && World::get_world()->map.can_place(hover_col, hover_row)) {
		glm::u8vec4 ghost(255, 255, 255, 170);
		CharacterAnim const *anim = find_anim(selected_troop_name(selected_troop), Team::BLUE);
		if (anim != nullptr && anim->walk.ready()) {
		glm::vec2 ghost_half = anim->walk.half;
		glm::vec2 ghost_at = anim->sprite_center(glm::vec2(World::get_world()->map.cell_center(hover_col, hover_row)), 1, false);
		glm::vec2 ghost_shadow = ghost_at;
		if (selected_troop == TroopType::ORANGE_FLYER) ghost_at.y += flight_altitude;
		GLuint ghost_tex = anim->walk.frames[0];
		glm::vec2 ghost_uv_min = anim->walk.uv_min;
		glm::vec2 ghost_uv_max = anim->walk.uv_max;
		if (bar_vao_ != 0) {
			std::vector< ColorVertex > shadow;
			add_foot_shadow(shadow, ghost_shadow, ghost_half, glm::u8vec3(18, 10, 6));
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
			glBufferData(GL_ARRAY_BUFFER, shadow.size() * sizeof(ColorVertex), shadow.data(), GL_DYNAMIC_DRAW);
			glUseProgram(color_program->program);
			glBindVertexArray(bar_vao_);
			glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip));
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)shadow.size());
			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glUseProgram(0);
		}
		draw_sprite(clip, ghost_at, ghost_half, ghost, ghost_tex, ghost_uv_min, ghost_uv_max);
		}
	}

	glViewport(0, 0, (GLsizei)drawable_size.x, (GLsizei)drawable_size.y);
	draw_bar();
	draw_unit_stats();
	if (!practice_) draw_match_clock();
	if (practice_) draw_practice_banner();
	if (won_) draw_victory_overlay();
	else if (lost_) draw_defeat_overlay();
	draw_gear_button();
	settings_.draw(drawable_size);

	GL_ERRORS();
}

glm::mat4 PlayMode::clip_from_world(float aspect) const {
	glm::vec3 mn = World::get_world()->map.bounds_min();
	glm::vec3 mx = World::get_world()->map.bounds_max();
	constexpr float margin = 1.2f;
	float half_w = 0.5f * (mx.x - mn.x) + margin;
	float half_h = 0.5f * (mx.y - mn.y) + margin;
	if (half_w < half_h * aspect) half_w = half_h * aspect;
	else half_h = half_w / aspect;

	glm::vec2 normal_center;
	float normal_half_h;
	if (half_h <= max_view_half_h) {
		float cx = 0.5f * (mn.x + mx.x);
		float cy = 0.5f * (mn.y + mx.y);
		normal_center = glm::vec2(cx, cy);
		normal_half_h = half_h;
	} else {
		normal_center = camera;
		normal_half_h = max_view_half_h;
	}

	glm::vec2 tree = World::get_world()->map.base_center(false);
	float tree_top = tree.y + World::get_world()->map.base_half().y;
	float pause_half_h = max_view_half_h;
	glm::vec2 pause_center(tree.x, tree_top + margin - pause_half_h);

	glm::vec2 blend_camera = glm::mix(normal_center, pause_center, upgrade_t);
	float blend_h = glm::mix(normal_half_h, pause_half_h, upgrade_t);
	float blend_w = blend_h * aspect;

	return glm::ortho(blend_camera.x - blend_w, blend_camera.x + blend_w, blend_camera.y - blend_h, blend_camera.y + blend_h, -5.0f, 5.0f);
}

void PlayMode::clamp_camera() {
	glm::vec2 mn = glm::vec2(World::get_world()->map.bounds_min()) - glm::vec2(1.2f);
	glm::vec2 mx = glm::vec2(World::get_world()->map.bounds_max()) + glm::vec2(1.2f);
	glm::vec2 half(max_view_half_h * map_aspect(), max_view_half_h);
	for (int i = 0; i < 2; i++) {
		if (mx[i] - mn[i] <= 2.0f * half[i])
			camera[i] = 0.5f * (mn[i] + mx[i]);
		else
			camera[i] = glm::clamp(camera[i], mn[i] + half[i], mx[i] - half[i]);
	}
}

namespace {

struct BarPlaces {
	float slot_x = 0.0f;
	float slot_x2 = 0.0f;
	float slot_y = 0.0f;
	float side = 0.0f;
	float coin_cx = 0.0f;
	float coin_cy = 0.0f;
	float seed_cx = 0.0f;
	float seed_text_left = 0.0f;
	float icon_w = 0.0f;
	float icon_h = 0.0f;
	float text_left = 0.0f;
	float text_h = 0.0f;
};

BarPlaces bar_places(glm::uvec2 window, float bar_frac, float icon_aspect) {
	BarPlaces p;
	float map_h = float(window.y) * (1.0f - bar_frac);
	float bar_h = float(window.y) - map_h;
	float pad = bar_h * 0.16f;
	p.side = bar_h - pad * 2.0f;
	p.icon_h = p.side * 0.6f;
	p.icon_w = p.icon_h * std::clamp(icon_aspect, 0.35f, 1.4f);
	float gap = pad * 0.55f;
	p.text_h = bar_h * 0.42f;
	p.coin_cx = pad + p.icon_w * 0.5f;
	p.coin_cy = map_h + bar_h * 0.5f;
	p.text_left = p.coin_cx + p.icon_w * 0.5f + gap;
	float seed_text_w = 2.0f * p.text_h;
	float seed_left = float(window.x) - pad - (p.icon_w + gap + seed_text_w);
	p.seed_cx = seed_left + p.icon_w * 0.5f;
	p.seed_text_left = p.seed_cx + p.icon_w * 0.5f + gap;
	constexpr float resource_digits = 3.0f;
	float text_w = resource_digits * p.text_h;

	p.slot_x = p.text_left + text_w + gap;
	p.slot_x2 = p.slot_x + p.side + gap + 0.5f;
	p.slot_y = map_h + pad;
	return p;
}

float bar_slot_x(BarPlaces const &p, int index) {
	return p.slot_x + (p.slot_x2 - p.slot_x) * float(index);
}

} // namespace

float PlayMode::map_aspect() const {
	float map_h = float(std::max(window_size.y, 1u)) * (1.0f - bar_frac_);
	return float(std::max(window_size.x, 1u)) / map_h;
}

bool PlayMode::pointer_on_slot(){
	if (window_size.x == 0 || window_size.y == 0) return false;
	BarPlaces slot = bar_places(window_size, bar_frac_, drop_icon_aspect());
	int index = 0;
	for (auto const &anim : characters_) {
		if (!anim.show_in_bar) continue;
		float x = bar_slot_x(slot, index);
		++index;
		if (mouse.x >= x && mouse.x <= x + slot.side
			&& mouse.y >= slot.slot_y && mouse.y <= slot.slot_y + slot.side) {
			selected_troop = troop_type_from_name(anim.troop_name);
			return true;
		}
	}
	return false;
}

int PlayMode::hovered_bar_slot() const {
	if (window_size.x == 0 || window_size.y == 0) return -1;
	BarPlaces slot = bar_places(window_size, bar_frac_, drop_icon_aspect());
	int index = 0;
	for (auto const &anim : characters_) {
		if (!anim.show_in_bar) continue;
		float x = bar_slot_x(slot, index);
		if (mouse.x >= x && mouse.x <= x + slot.side
			&& mouse.y >= slot.slot_y && mouse.y <= slot.slot_y + slot.side) return index;
		++index;
	}
	return -1;
}

bool PlayMode::mouse_to_world(glm::vec3 &hit) const {
	if (window_size.x == 0 || window_size.y == 0 || drawable_size.y == 0) return false;
	float map_h = float(window_size.y) * (1.0f - bar_frac_);
	if (map_h <= 1.0f || mouse.y >= map_h) return false;
	glm::mat4 world_from_clip = glm::inverse(clip_from_world(map_aspect()));
	float ndc_x = (mouse.x / float(window_size.x)) * 2.0f - 1.0f;
	float ndc_y = 1.0f - (mouse.y / map_h) * 2.0f;
	glm::vec4 w = world_from_clip * glm::vec4(ndc_x, ndc_y, 0.0f, 1.0f);
	if (w.w == 0.0f) return false;
	w /= w.w;
	hit = glm::vec3(w);
	return true;
}

void PlayMode::refresh_hover() {
	hover_col = -1;
	hover_row = -1;
	if (!dragging_) return;
	glm::vec3 hit;
	if (!mouse_to_world(hit)) return;
	int col = 0;
	int row = 0;
	if (World::get_world()->map.world_to_cell(hit, col, row)) {
		hover_col = col;
		hover_row = row;
	}
}

void PlayMode::place_troop(glm::vec2 spawn_pos) {
	int col = 0;
	int row = 0;
	if (!World::get_world()->map.world_to_cell(glm::vec3(spawn_pos, 0.0f), col, row)) return;
	if (!World::get_world()->map.can_place(col, row)) return;

	size_t troops_before = World::get_world()->troops.size();
	int resources_ = World::get_world()->get_player_resources();

	if (selected_troop == TroopType::CHERRY_BRAWLER){
		if (resources_ < player_data.cherry.resource_cost) return;

		World::get_world()->subtract_player_resources(player_data.cherry.resource_cost);
		glm::vec2 pos(World::get_world()->map.cell_center(col, row));

		World::get_world()->troops.push_back(std::make_shared<Brawler>(pos, &player_data.cherry, Team::BLUE));
	} 
	else if (selected_troop == TroopType::BANANA_RANGED){
		if (resources_ < player_data.banana.resource_cost) return;

		World::get_world()->subtract_player_resources(player_data.banana.resource_cost);
		glm::vec2 pos(World::get_world()->map.cell_center(col, row));
		World::get_world()->troops.push_back(std::make_shared<Ranged>(pos, &player_data.banana, Team::BLUE));
	} 
	else if (selected_troop == TroopType::PINEAPPLE_HEALER){
		if (resources_ < player_data.pineapple.resource_cost) return;

		World::get_world()->subtract_player_resources(player_data.pineapple.resource_cost);
		glm::vec2 pos(World::get_world()->map.cell_center(col, row));
		World::get_world()->troops.push_back(std::make_shared<Healer>(pos, &player_data.pineapple, Team::BLUE));
	}
	else if (selected_troop == TroopType::ORANGE_FLYER){
		if (resources_ < player_data.orange.resource_cost) return;

		World::get_world()->subtract_player_resources(player_data.orange.resource_cost);
		glm::vec2 pos(World::get_world()->map.cell_center(col, row));
		World::get_world()->troops.push_back(std::make_shared<Flyer>(pos, &player_data.orange, Team::BLUE));
	}
	else if (selected_troop == TroopType::BLUEBERRY_COLLECTOR) {
		if (resources_ < player_data.blueberry.resource_cost) return;

		World::get_world()->subtract_player_resources(player_data.blueberry.resource_cost);
		glm::vec2 pos(World::get_world()->map.cell_center(col, row));
		World::get_world()->troops.push_back(std::make_shared<Collector>(pos, &player_data.blueberry, Team::BLUE));
	}

	if (World::get_world()->troops.size() > troops_before) {
		World::get_world()->troops.back()->begin_sprout();
		// In the tutorial, troops wait where they're dropped until the player gives the first order,
		// so the select and move steps aren't chasing a unit that wanders off toward the enemy tree.
		if (practice_ && lesson_ < 3) {
			Order hold;
			hold.type = OrderType::Hold;
			World::get_world()->troops.back()->give_order(hold);
		}
	}
}

// Temp function for prototype
namespace {

// 0..3 cherry, 4 place blueberry, 5 wait for the drop to pay out, 6 summary.
constexpr int kPracticeSummary = 6;
constexpr int kPracticeDropValue = 5;

char const *practice_prompt(int lesson) {
	switch (lesson) {
		case 0: return "Drag the cherry from the bar onto your side.";
		case 1: return "Note that the cherry cost water. Drag a box around the cherry to select it.";
		case 2: return "Right-click open ground. The flag is one example.";
		case 3: return "Right-click the enemy cherry to attack it.";
		case 4: return "Drag a blueberry onto your side. It gathers water drops and seeds.";
		case 5: return "It hauls the resource home.";
		default: return "Destroy the enemy tree on the right to win.";
	}
}

// Shown under the main line once resources matter, and again on the summary.
char const *practice_aside(int lesson) {
	if (lesson == 5 || lesson >= kPracticeSummary) return "In a match, resources cap at 10. You can also press spacebar to spend seeds on upgrades.";
	return nullptr;
}

std::shared_ptr< Troop > first_named(char const *name, Team team) {
	for (auto const &troop : World::get_world()->troops) {
		if (troop && !troop->is_dead() && troop->get_team() == team && troop->get_name() == name) return troop;
	}
	return nullptr;
}

bool blue_has_order(OrderType type) {
	for (auto const &troop : World::get_world()->troops) {
		if (!troop || troop->is_dead() || troop->get_team() != Team::BLUE) continue;
		if (troop->get_order().type == type) return true;
	}
	return false;
}

// The move and attack lessons need a selected unit; right-clicking with nothing selected does nothing.
bool needs_reselect(int lesson) {
	if (lesson != 2 && lesson != 3) return false;
	for (auto const &troop : World::get_world()->troops) {
		if (troop && !troop->is_dead() && troop->get_team() == Team::BLUE && troop->is_selected()) return false;
	}
	return true;
}

bool blue_collector_carrying() {
	for (auto const &troop : World::get_world()->troops) {
		if (!troop || troop->is_dead() || troop->get_team() != Team::BLUE) continue;
		if (troop->get_name() != "BlueberryCollector") continue;
		Collector *collector = dynamic_cast<Collector *>(troop.get());
		if (collector != nullptr && collector->is_carrying_resource()) return true;
	}
	return false;
}

// The drop a blueberry is hauling, or the free drop nearest the friendly tree.
std::shared_ptr<WaterDrop> practice_focus_drop() {
	World *world = World::get_world();
	for (auto const &troop : world->troops) {
		if (!troop || troop->is_dead() || troop->get_team() != Team::BLUE) continue;
		if (troop->get_name() != "BlueberryCollector") continue;
		Collector *collector = dynamic_cast<Collector *>(troop.get());
		if (collector == nullptr) continue;
		if (auto carried = collector->carried_drop()) return carried;
	}
	std::shared_ptr<WaterDrop> best;
	float best_d = std::numeric_limits<float>::infinity();
	glm::vec2 base = world->map.base_center(false);
	for (auto const &drop : world->water_drops) {
		if (!drop || drop->collected || drop->being_carried) continue;
		float d = glm::distance(drop->position, base);
		if (d < best_d) {
			best_d = d;
			best = drop;
		}
	}
	return best;
}

// A walkable cell near `from` for the move lesson's flag: straight ahead toward the enemy first,
// then rows above and below, then behind, so a river or rock in the way doesn't hide the flag.
bool flag_spot(glm::vec2 from, glm::vec2 &spot) {
	Map &map = World::get_world()->map;
	int col = 0, row = 0;
	if (!map.world_to_cell(glm::vec3(from, 0.0f), col, row)) return false;
	int const col_steps[] = {3, 2, 4, 1, 5, -1, -2, -3};
	int const row_steps[] = {0, -1, 1, -2, 2};
	for (int dr : row_steps) {
		for (int dc : col_steps) {
			if (!map.is_walkable(col + dc, row + dr)) continue;
			spot = glm::vec2(map.cell_center(col + dc, row + dr));
			return true;
		}
	}
	return false;
}

// Tutorial summary buttons, in the title screen's ui space (y from -1 to 1, x scaled by aspect).
const glm::vec2 kPracticePlayCenter(-0.40f, 0.62f);
const glm::vec2 kPracticeTitleCenter(0.40f, 0.62f);
const glm::vec2 kPracticeButtonHalf(0.32f, 0.062f);

glm::mat4 clip_from_ui(glm::uvec2 window) {
	float aspect = float(window.x) / float(window.y);
	return glm::mat4(
		1.0f / aspect, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	);
}

} // namespace

void PlayMode::spawn_practice_enemy() {
	Map &map = World::get_world()->map;
	int row = map.rows() / 2;
	for (int col = map.cols() - 1; col >= 0; --col) {
		if (!map.is_walkable(col, row) || map.can_place(col, row)) continue;
		glm::vec2 pos(map.cell_center(col, row));
		World::get_world()->troops.push_back(std::make_shared<Brawler>(
			pos, &player_data.cherry, Team::RED));
		World::get_world()->troops.back()->begin_sprout();
		return;
	}
}

void PlayMode::advance_practice() {
	if (lesson_ == 0 && first_named("CherryBrawler", Team::BLUE)) lesson_ = 1;
	if (lesson_ == 1) {
		for (auto const &troop : World::get_world()->troops) {
			if (troop && !troop->is_dead() && troop->get_name() == "CherryBrawler" && troop->is_selected()) {
				lesson_ = 2;
				break;
			}
		}
	}
	if (lesson_ == 2 && blue_has_order(OrderType::Move)) lesson_ = 3;
	if (lesson_ == 3) {
		if (!first_named("CherryBrawler", Team::RED) && !blue_has_order(OrderType::Attack)) spawn_practice_enemy();
		if (blue_has_order(OrderType::Attack)) lesson_ = 4;
	}
	if (lesson_ == 4 || lesson_ == 5) {
		if (!practice_gather_ready_) prepare_practice_gather();
	}
	if (lesson_ == 4 && first_named("BlueberryCollector", Team::BLUE)) lesson_ = 5;
	if (lesson_ == 5) {
		if (!first_named("BlueberryCollector", Team::BLUE)) {
			lesson_ = 4;
			practice_saw_carry_ = false;
		} else {
			int resources = World::get_world()->get_player_resources();
			bool carrying = blue_collector_carrying();
			if (carrying) {
				practice_saw_carry_ = true;
				practice_resources_while_carrying_ = resources;
				// Regen shares the resource cap. Keep the cap above this load so the delivery still adds.
				int need_max = resources + kPracticeDropValue;
				if (World::get_world()->max_resources < need_max) World::get_world()->max_resources = need_max;
			} else if (practice_saw_carry_ && resources >= practice_resources_while_carrying_ + kPracticeDropValue) {
				lesson_ = kPracticeSummary;
			} else if (practice_saw_carry_) {
				// The load was dropped short of the tree. Wait for the next delivery.
				practice_saw_carry_ = false;
			}
		}
	}
}

void PlayMode::prepare_practice_gather() {
	practice_gather_ready_ = true;
	World *world = World::get_world();
	int cost = player_data.blueberry.resource_cost;
	if (!first_named("BlueberryCollector", Team::BLUE) && world->get_player_resources() < cost) {
		world->add_player_resources(cost - world->get_player_resources());
	}
	// Base regen and the starting stock share a cap of 10, so a delivered drop often adds nothing.
	// Leave room for this lesson's drop, plus a little regen, so the counter actually rises.
	int need_max = world->get_player_resources() + kPracticeDropValue + 3;
	if (world->max_resources < need_max) world->max_resources = need_max;

	Map &map = world->map;
	int col = 0;
	int row = 0;
	glm::vec2 base = map.base_center(false);
	if (!map.world_to_cell(glm::vec3(base, 0.0f), col, row)) return;
	int const col_steps[] = {3, 2, 4, 1, 5};
	int const row_steps[] = {0, -1, 1, -2, 2};
	for (int dc : col_steps) {
		for (int dr : row_steps) {
			int c = col + dc;
			int r = row + dr;
			if (!map.is_walkable(c, r)) continue;
			glm::vec2 spot(map.cell_center(c, r));
			if (spot.x >= map.friendly_base_min().x && spot.x <= map.friendly_base_max().x
				&& spot.y >= map.friendly_base_min().y && spot.y <= map.friendly_base_max().y) continue;
			world->water_drops.push_back(std::make_shared<WaterDrop>(spot, kPracticeDropValue, false, false));
			return;
		}
	}
}

bool PlayMode::practice_button(glm::vec2 cursor, bool &start_game) const {
	if (!practice_ || lesson_ < kPracticeSummary || window_size.x == 0 || window_size.y == 0) return false;
	float aspect = float(window_size.x) / float(window_size.y);
	glm::vec2 ui(
		(cursor.x / float(window_size.x) * 2.0f - 1.0f) * aspect,
		1.0f - cursor.y / float(window_size.y) * 2.0f
	);
	struct Choice { glm::vec2 center; bool start; };
	Choice const choices[2] = {
		{kPracticePlayCenter, true},
		{kPracticeTitleCenter, false},
	};
	for (Choice const &choice : choices) {
		glm::vec2 d = glm::abs(ui - choice.center);
		if (d.x <= kPracticeButtonHalf.x && d.y <= kPracticeButtonHalf.y) {
			start_game = choice.start;
			return true;
		}
	}
	return false;
}

void PlayMode::draw_practice_hints(glm::mat4 const &clip) {
	if (bar_vao_ == 0) return;
	struct ColorVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};
	std::vector< ColorVertex > verts;
	auto rect = [&](glm::vec2 mn, glm::vec2 mx, glm::u8vec4 color) {
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mx.y, 0.0f), color});
	};
	float pulse = 0.5f + 0.5f * std::sin(time_ * 4.0f);
	glm::u8vec4 ink(255, 214, 90, (uint8_t)std::lround(140.0f + 80.0f * pulse));

	bool reselect = needs_reselect(lesson_);
	if (lesson_ == 1 || lesson_ == 2 || reselect) {
		std::shared_ptr< Troop > fruit = first_named("CherryBrawler", Team::BLUE);
		if (!fruit) {
			for (auto const &troop : World::get_world()->troops) {
				if (troop && !troop->is_dead() && troop->get_team() == Team::BLUE) { fruit = troop; break; }
			}
		}
		if (fruit) {
			glm::vec2 at = fruit->get_position();
			if (lesson_ == 1 || reselect) {
				float reach = glm::mix(0.35f, 1.5f, pulse);
				rect(at - glm::vec2(reach), at + glm::vec2(reach), glm::u8vec4(255, 214, 90, 50));
				float t = 0.08f;
				rect(at + glm::vec2(-reach, reach - t), at + glm::vec2(reach, reach), ink);
				rect(at + glm::vec2(-reach, -reach), at + glm::vec2(reach, -reach + t), ink);
				rect(at + glm::vec2(-reach, -reach), at + glm::vec2(-reach + t, reach), ink);
				rect(at + glm::vec2(reach - t, -reach), at + glm::vec2(reach, reach), ink);
			} else {
				glm::vec2 flag;
				if (flag_spot(at, flag)) {
					rect(flag + glm::vec2(-0.08f, -0.7f), flag + glm::vec2(0.08f, 0.55f), ink);
					verts.push_back({glm::vec3(flag.x, flag.y + 0.85f, 0.0f), ink});
					verts.push_back({glm::vec3(flag.x + 0.7f, flag.y + 0.55f, 0.0f), ink});
					verts.push_back({glm::vec3(flag.x, flag.y + 0.25f, 0.0f), ink});
				}
			}
		}
	}
	auto ring = [&](glm::vec2 at, float radius) {
		constexpr int segs = 18;
		for (int i = 0; i < segs; ++i) {
			float a0 = float(i) / float(segs) * 6.2831853f;
			float a1 = float(i + 1) / float(segs) * 6.2831853f;
			glm::vec2 p0 = at + radius * glm::vec2(std::cos(a0), std::sin(a0));
			glm::vec2 p1 = at + radius * glm::vec2(std::cos(a1), std::sin(a1));
			glm::vec2 q0 = at + (radius + 0.12f) * glm::vec2(std::cos(a0), std::sin(a0));
			glm::vec2 q1 = at + (radius + 0.12f) * glm::vec2(std::cos(a1), std::sin(a1));
			verts.push_back({glm::vec3(p0, 0.0f), ink});
			verts.push_back({glm::vec3(q0, 0.0f), ink});
			verts.push_back({glm::vec3(q1, 0.0f), ink});
			verts.push_back({glm::vec3(p0, 0.0f), ink});
			verts.push_back({glm::vec3(q1, 0.0f), ink});
			verts.push_back({glm::vec3(p1, 0.0f), ink});
		}
	};
	if (lesson_ == 3) {
		auto enemy = first_named("CherryBrawler", Team::RED);
		if (enemy) ring(enemy->get_position(), glm::mix(0.9f, 1.35f, pulse));
	}
	if (lesson_ == 4 || lesson_ == 5) {
		if (auto drop = practice_focus_drop()) ring(drop->position, glm::mix(0.55f, 0.9f, pulse));
	}
	if (verts.empty()) return;
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ColorVertex), verts.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
}

void PlayMode::draw_practice_banner() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;
	struct ColorVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};
	std::vector< ColorVertex > verts;
	auto rect = [&](glm::vec2 mn, glm::vec2 mx, glm::u8vec4 color) {
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mx.y, 0.0f), color});
	};
	bool reselect = needs_reselect(lesson_);
	std::string prompt = reselect ? "Select your cherry first: drag a box around it." : practice_prompt(lesson_);
	char const *aside = reselect ? nullptr : practice_aside(lesson_);
	auto text_width = [&](std::string const &text, float height) {
		float advance = 0.0f;
		ui_font->layout(text, &advance);
		float glyph_px = (height * 0.5f * float(window_size.y)) / float(ui_font->pixel_height);
		return advance * glyph_px * (2.0f / float(window_size.x));
	};
	float prompt_h = 0.07f;
	float pad_x = 0.045f;
	float pad_y = 0.02f;
	float line_gap = aside ? 0.014f : 0.0f;
	float max_text_w = 2.0f * (0.86f - pad_x);
	float widest_text = std::max(text_width(prompt, prompt_h), aside ? text_width(aside, prompt_h) : 0.0f);
	if (widest_text > max_text_w) prompt_h *= max_text_w / widest_text;
	float prompt_w = text_width(prompt, prompt_h);
	float aside_w = aside ? text_width(aside, prompt_h) : 0.0f;
	float block_h = prompt_h + (aside ? prompt_h + line_gap : 0.0f);
	float prompt_cy = 0.90f;
	float half_w = std::min(0.5f * std::max(prompt_w, aside_w) + pad_x, 0.86f);
	rect(glm::vec2(-half_w, prompt_cy - block_h * 0.5f - pad_y), glm::vec2(half_w, prompt_cy + block_h * 0.5f + pad_y), glm::u8vec4(236, 222, 186, 230));
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ColorVertex), verts.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);

	// Clip x and y both span -1..1, so the same scale stretches glyphs on a wide window.
	float px_w = 2.0f / float(window_size.x);
	float px_h = 2.0f / float(window_size.y);
	auto place_text = [&](std::string const &text, glm::vec2 center, float height) {
		float advance = 0.0f;
		ui_font->layout(text, &advance);
		float glyph_px = (height * 0.5f * float(window_size.y)) / float(ui_font->pixel_height);
		float scale_x = glyph_px * px_w;
		float scale_y = glyph_px * px_h;
		glm::vec3 anchor(center.x - 0.5f * advance * scale_x, center.y - kFontCapCenter * height, 0.0f);
		return std::tuple(anchor, glm::vec3(scale_x, 0.0f, 0.0f), glm::vec3(0.0f, scale_y, 0.0f));
	};
	{
		TextRenderer renderer(glm::mat4(1.0f));
		glm::u8vec4 ink(27, 16, 18, 255);
		float main_line = aside ? prompt_cy + 0.5f * (prompt_h + line_gap) : prompt_cy;
		float aside_line = prompt_cy - 0.5f * (prompt_h + line_gap);
		auto [anchor, x_axis, y_axis] = place_text(prompt, glm::vec2(0.0f, main_line), prompt_h);
		renderer.draw_text(*ui_font, prompt, anchor, x_axis, y_axis, ink);
		if (aside) {
			auto [aside_anchor, aside_x, aside_y] = place_text(aside, glm::vec2(0.0f, aside_line), prompt_h);
			renderer.draw_text(*ui_font, aside, aside_anchor, aside_x, aside_y, ink);
		}
	}

	if (lesson_ >= kPracticeSummary) {
		// Same buttons as the title screen: lift on hover, press down while held, bold labels.
		auto lift = [&](int which) {
			if (practice_hover_ != which) return glm::vec2(0.0f);
			return practice_pressed_ == which ? glm::vec2(0.0f, -0.012f) : glm::vec2(0.0f, 0.012f);
		};
		UiDraw::Mesh buttons;
		UiDraw::paint_button(buttons, kPracticePlayCenter, kPracticeButtonHalf, lift(0),
			practice_hover_ == 0 ? UiDraw::kCherryLight : UiDraw::kCherry);
		UiDraw::paint_button(buttons, kPracticeTitleCenter, kPracticeButtonHalf, lift(1),
			practice_hover_ == 1 ? UiDraw::kPaperLight : UiDraw::kPaperShade);

		glm::mat4 ui_to_clip = clip_from_ui(window_size);
		glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
		glBufferData(GL_ARRAY_BUFFER, buttons.size() * sizeof(UiDraw::Vertex), buttons.data(), GL_DYNAMIC_DRAW);
		glUseProgram(color_program->program);
		glBindVertexArray(bar_vao_);
		glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(ui_to_clip));
		glDrawArrays(GL_TRIANGLES, 0, (GLsizei)buttons.size());
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glUseProgram(0);

		TextRenderer renderer(ui_to_clip);
		UiDraw::draw_bold_text(renderer, *ui_font, "PLAY", kPracticePlayCenter + lift(0), 0.068f, 0.002f, UiDraw::kCream);
		UiDraw::draw_bold_text(renderer, *ui_font, "TITLE", kPracticeTitleCenter + lift(1), 0.068f, 0.002f, UiDraw::kInk);
	}
}

void PlayMode::load_sprite_png(std::string const &file, GLuint &tex, glm::vec2 &uv_min, glm::vec2 &uv_max, glm::vec2 &half, float height) {
	glm::uvec2 size(0);
	std::vector< glm::u8vec4 > pixels;
	load_png(data_path(file), &size, &pixels, LowerLeftOrigin);
	if (size.x == 0 || size.y == 0 || pixels.empty()) {
		throw std::runtime_error("PlayMode: " + file + " is empty");
	}

	int min_x = (int)size.x;
	int min_y = (int)size.y;
	int max_x = -1;
	int max_y = -1;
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
		throw std::runtime_error("PlayMode: " + file + " has no visible pixels");
	}

	uv_min = glm::vec2(float(min_x) / float(size.x), float(min_y) / float(size.y));
	uv_max = glm::vec2(float(max_x + 1) / float(size.x), float(max_y + 1) / float(size.y));
	float aspect = float(max_x - min_x + 1) / float(max_y - min_y + 1);
	half = glm::vec2(height * aspect, height) * 0.5f;

	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, (GLsizei)size.x, (GLsizei)size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void PlayMode::load_roots() {
	static char const *names[] = {
		"a",
		"b1","b2","b3",
		"c1","c2","c3",
		"d1","d2","d3",
		"e1","e2","e3",
		"f1","f2","f3",
		"g1","g2","g3",
		"h1","h2","h3",
	};
	static glm::vec2 const positions[] = {
		{0, 0},
		{221, 1234},  {458, 1247},  {627, 1245},
		{863, 780},   {849, 1071},  {845, 1355},
		{1074, 1230}, {1219, 1236}, {1433, 1226},
		{1681, 1203}, {1922, 1221}, {2141, 1225},
		{2332, 1267}, {2539, 1270}, {2758, 1261},
		{2961, 1255}, {3137, 1263}, {3317, 1261},
		{3521, 961},  {3521, 1218}, {3507, 1432},
	};
	for (int i = 0; i < 22; i++) {
		char const *name = names[i];
		glm::uvec2 size(0);
		std::vector<glm::u8vec4> pixels;
		load_png(data_path(std::string("roots/") + name + ".png"), &size, &pixels, LowerLeftOrigin);

		RootPiece piece;
		piece.name = name;
		piece.mn = glm::vec2(0.0f);
		piece.mx = glm::vec2(size) / roots_px_per_unit;

		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glGenTextures(1, &piece.tex);
		glBindTexture(GL_TEXTURE_2D, piece.tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, (GLsizei)size.x, (GLsizei)size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glGenerateMipmap(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, 0);

		if (name[0] != 'a') {
			piece.has_button = true;
			piece.button_px = glm::vec2(positions[i].x, 1620.0f - positions[i].y) / roots_px_per_unit;
			load_sprite_png("upgrades/" + std::string(name) + ".png", piece.button_tex, piece.button_uv_min, piece.button_uv_max, piece.icon_half, upgrade_button_size);
			piece.unlocked = false;
		}

		roots.push_back(piece);
	}
}

PlayMode::RootPiece *PlayMode::find_root(std::string const &name) {
	for (auto &root : roots) {
		if (root.name == name) return &root;
	}
	return nullptr;
}

float PlayMode::load_frames(std::string const &prefix, int count, GLuint *tex, glm::vec2 &uv_min, glm::vec2 &uv_max, glm::vec2 &half, glm::vec2 &offset, float px_scale) {
	struct Image {
		glm::uvec2 size = glm::uvec2(0);
		std::vector< glm::u8vec4 > pixels;
	};
	std::vector< Image > images(count);
	int min_x = 0;
	int min_y = 0;
	int max_x = -1;
	int max_y = -1;
	for (int i = 0; i < count; ++i) {
		std::string file = prefix + std::to_string(i + 1) + ".png";
		load_png(data_path(file), &images[i].size, &images[i].pixels, LowerLeftOrigin);
		if (images[i].size.x == 0 || images[i].size.y == 0 || images[i].pixels.empty()) {
			throw std::runtime_error("PlayMode: " + file + " is empty");
		}
		if (i > 0 && images[i].size != images[0].size) {
			throw std::runtime_error("PlayMode: " + prefix + " frames are not the same size");
		}
		for (int y = 0; y < (int)images[i].size.y; ++y) {
			for (int x = 0; x < (int)images[i].size.x; ++x) {
				if (images[i].pixels[(size_t)y * images[i].size.x + (size_t)x].a <= 20) continue;
				if (max_x < 0) {
					min_x = max_x = x;
					min_y = max_y = y;
				} else {
					min_x = std::min(min_x, x);
					min_y = std::min(min_y, y);
					max_x = std::max(max_x, x);
					max_y = std::max(max_y, y);
				}
			}
		}
	}
	if (max_x < min_x || max_y < min_y) {
		throw std::runtime_error("PlayMode: " + prefix + " frames have no visible pixels");
	}
	glm::uvec2 size = images[0].size;
	uv_min = glm::vec2(float(min_x) / float(size.x), float(min_y) / float(size.y));
	uv_max = glm::vec2(float(max_x + 1) / float(size.x), float(max_y + 1) / float(size.y));
	int crop_w = max_x - min_x + 1;
	int crop_h = max_y - min_y + 1;
	if (px_scale <= 0.0f) px_scale = 1.7f / float(crop_h);
	half = glm::vec2(float(crop_w), float(crop_h)) * px_scale * 0.5f;
	float crop_cx = (float(min_x) + float(max_x + 1)) * 0.5f;
	float crop_cy = (float(min_y) + float(max_y + 1)) * 0.5f;
	offset = glm::vec2(crop_cx - float(size.x) * 0.5f, crop_cy - float(size.y) * 0.5f) * px_scale;

	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	for (int i = 0; i < count; ++i) {
		glGenTextures(1, &tex[i]);
		glBindTexture(GL_TEXTURE_2D, tex[i]);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, (GLsizei)size.x, (GLsizei)size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, images[i].pixels.data());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glGenerateMipmap(GL_TEXTURE_2D);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	return px_scale;
}

CharacterAnim const *PlayMode::find_anim(std::string const &troop_name, Team team) const {
	CharacterAnim const *fallback = nullptr;
	for (auto const &anim : characters_) {
		if (anim.troop_name != troop_name) continue;
		if (anim.team == team) return &anim;
		if (fallback == nullptr) fallback = &anim;
	}
	return fallback;
}

void PlayMode::load_character(CharacterAnimDesc const &desc) {
	CharacterAnim anim;
	anim.troop_name = desc.troop_name;
	anim.team = desc.team;
	anim.art_faces_left = desc.art_faces_left;
	anim.show_in_bar = desc.show_in_bar && desc.team == Team::BLUE;
	anim.fit_bar_icon = desc.fit_bar_icon;

	anim.walk.frames.assign((size_t)desc.walk_frames, 0);
	float scale = load_frames(desc.walk_prefix, desc.walk_frames, anim.walk.frames.data(), anim.walk.uv_min, anim.walk.uv_max, anim.walk.half, anim.walk.offset, 0.0f);
	if (desc.attack_prefix != nullptr && desc.attack_prefix[0] != '\0' && desc.attack_frames > 0) {
		anim.attack.frames.assign((size_t)desc.attack_frames, 0);
		load_frames(desc.attack_prefix, desc.attack_frames, anim.attack.frames.data(), anim.attack.uv_min, anim.attack.uv_max, anim.attack.half, anim.attack.offset, scale);
	}
	if (desc.carry_prefix != nullptr && desc.carry_prefix[0] != '\0' && desc.walk_frames > 0) {
		anim.carry.frames.assign((size_t)desc.walk_frames, 0);
		load_frames(desc.carry_prefix, desc.walk_frames, anim.carry.frames.data(), anim.carry.uv_min, anim.carry.uv_max, anim.carry.half, anim.carry.offset, scale);
	}
	if (desc.center_bar_icon && desc.walk_frames > 0) {
		// Alpha-weighted middle of the first walk frame, measured across the walk crop.
		glm::uvec2 size(0);
		std::vector< glm::u8vec4 > pixels;
		load_png(data_path(std::string(desc.walk_prefix) + "1.png"), &size, &pixels, LowerLeftOrigin);
		double weighted_x = 0.0;
		double weight = 0.0;
		for (uint32_t y = 0; y < size.y; ++y) {
			for (uint32_t x = 0; x < size.x; ++x) {
				uint8_t a = pixels[(size_t)y * size.x + x].a;
				if (a <= 20) continue;
				weighted_x += (double(x) + 0.5) * double(a);
				weight += double(a);
			}
		}
		float crop_w = anim.walk.uv_max.x - anim.walk.uv_min.x;
		if (weight > 0.0 && size.x > 0 && crop_w > 0.0f) {
			float mass_u = float(weighted_x / weight) / float(size.x);
			float crop_mid = 0.5f * (anim.walk.uv_min.x + anim.walk.uv_max.x);
			anim.bar_icon_shift = (mass_u - crop_mid) / crop_w;
		}
	}
	// The crop sits on the cell center, so the feet land on the bottom edge. Lift the body into the cell.
	constexpr float place_lift = 0.45f;
	anim.walk.offset.y += place_lift;
	if (anim.attack.ready()) anim.attack.offset.y += place_lift;
	if (anim.carry.ready()) anim.carry.offset.y += place_lift;
	characters_.push_back(std::move(anim));
}

void PlayMode::load_troop_sprite() {
	// Add a row here to give a troop name its walk and attack frames.
	// troop_name must match the name passed when the unit is spawned.
	// art_faces_left: unflipped frames look toward -x. These strips look toward +x.
	// show_in_bar puts it in the bottom bar; fit_bar_icon keeps a non-square crop from stretching.
	// center_bar_icon centers the bar icon on the character's weight instead of its crop, for art with
	// a thin piece sticking far out to one side (the orange).
	static CharacterAnimDesc const roster[] = {
		{"CherryBrawler", Team::BLUE, "BlueTeam/Cherry/Walk/CherryBrawler_Walk-", 11, "BlueTeam/Cherry/Attack/CherryBrawler_Attack-", 11, false, true, false, false},
		{"CherryBrawler", Team::RED, "RedTeam/Cherry/Walk/CherryBrawler_Walk-", 11, "RedTeam/Cherry/Attack/CherryBrawler_Attack-", 11, false, false, false, false},
		{"BananaRanged", Team::BLUE, "BlueTeam/Banana/Walk/BananaRanged_Walk-", 11, "BlueTeam/Banana/Attack/BananaRanged_Attack-", 16, false, true, true, false},
		{"BananaRanged", Team::RED, "RedTeam/Banana/Walk/BananaRanged_Walk-", 11, "RedTeam/Banana/Attack/RBananaRanged_Attack-", 16, false, false, true, false},
		{"PineappleHealer", Team::BLUE, "BlueTeam/Pineapple/Walk/PineappleHealer_Walk-", 10, "BlueTeam/Pineapple/Attack/PineappleHealer_Heal-", 14, false, true, true, false},
		{"PineappleHealer", Team::RED, "RedTeam/Pineapple/Walk/PineappleHealer_Walk-", 10, "RedTeam/Pineapple/Attack/PineappleHealer_Heal-", 14, false, true, true, false},
		{"OrangeFlyer", Team::BLUE, "BlueTeam/Orange/Walk/OrangeFlying_Walk-", 5, "BlueTeam/Orange/Attack/OrangeFlyer_Attack-", 13, false, true, true, true},
		{"OrangeFlyer", Team::RED, "RedTeam/Orange/Walk/OrangeFlying_Walk-", 5, "RedTeam/Orange/Attack/OrangeFlyer_Attack-", 13, false, true, true, true},
		{"BlueberryCollector", Team::BLUE, "BlueTeam/Blueberry/Walk/BlueberryCollector_Walk-", 9, "BlueTeam/Blueberry/Collect/BlueberryCollector_Collect-", 8, false, true, true, false, "BlueTeam/Blueberry/Walk-Collected/BlueberryCollector_Walk-"},
		{"BlueberryCollector", Team::RED, "RedTeam/Blueberry/Walk/BlueberryCollector_Walk-", 9, "RedTeam/Blueberry/Collect/BlueberryCollector_Collect-", 8, false, true, true, false, "RedTeam/Blueberry/Walk-Collected/BlueberryCollector_Walk-"}
	};
	for (auto const &desc : roster) load_character(desc);
	load_sprite_png("Projectiles/banana_projectile.png", projectile_tex_, projectile_uv_min_, projectile_uv_max_, projectile_half_, 0.2f);
	load_sprite_png("Resources/water_drop.png", water_tex_, water_uv_min_, water_uv_max_, water_half_, 0.4f);
	load_sprite_png("Resources/seed.png", seed_tex_, seed_uv_min_, seed_uv_max_, seed_half_, 0.4f);

	glGenBuffers(1, &troop_vbo_);
	glGenVertexArrays(1, &troop_vao_);
	glBindVertexArray(troop_vao_);
	glBindBuffer(GL_ARRAY_BUFFER, troop_vbo_);


	glVertexAttribPointer(color_texture_program->Position_vec4, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)0);
	glEnableVertexAttribArray(color_texture_program->Position_vec4);
	glVertexAttribPointer(color_texture_program->Color_vec4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)sizeof(glm::vec3));
	glEnableVertexAttribArray(color_texture_program->Color_vec4);
	glVertexAttribPointer(color_texture_program->TexCoord_vec2, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2), (void *)(sizeof(glm::vec3) + sizeof(glm::u8vec4)));
	glEnableVertexAttribArray(color_texture_program->TexCoord_vec2);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenBuffers(1, &bar_vbo_);
	glGenVertexArrays(1, &bar_vao_);
	glBindVertexArray(bar_vao_);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glVertexAttribPointer(color_program->Position_vec4, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3) + sizeof(glm::u8vec4), (void *)0);
	glEnableVertexAttribArray(color_program->Position_vec4);
	glVertexAttribPointer(color_program->Color_vec4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(glm::vec3) + sizeof(glm::u8vec4), (void *)sizeof(glm::vec3));
	glEnableVertexAttribArray(color_program->Color_vec4);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	GL_ERRORS();
}

void PlayMode::draw_troops(glm::mat4 const &clip_from_world) {
	if (troop_vao_ == 0) return;

	// How far above its hover height an orange starts, so the entrance reads as a fall.
	constexpr float flight_drop = 4.5f;
	auto drop_lift = [](Troop *troop) {
		if (!troop->is_sprouting()) return 0.0f;
		TroopDataAsset const *data = troop->get_data_asset();
		if (data == nullptr || !data->is_flying) return 0.0f;
		float t = std::clamp(troop->sprout_progress(), 0.0f, 1.0f);
		float settle = 1.0f - (1.0f - t) * (1.0f - t);
		return flight_drop * (1.0f - settle);
	};

	// Depth is the feet, not the body. +Y is up the screen, so a larger foot y is farther away.
	auto foot_y = [&](Troop *troop) {
		float y = troop->get_position().y;
		CharacterAnim const *anim = find_anim(troop->get_name(), troop->get_team());
		if (anim == nullptr) return y;
		AnimClip const &clip = anim->clip_for(troop->get_pose());
		if (!clip.ready()) return y;
		glm::vec2 center = anim->sprite_center(troop->get_position(), troop->get_pose(), troop->faces_left());
		float feet = center.y - clip.half.y;
		if (troop->get_data_asset() != nullptr && troop->get_data_asset()->is_flying) feet += flight_altitude + drop_lift(troop);
		return feet;
	};
	struct Layered {
		float y = 0.0f;
		Troop *troop = nullptr;
	};
	std::vector< Layered > layered;
	layered.reserve(World::get_world()->troops.size());
	for (auto const &troop : World::get_world()->troops) {
		if (!troop || troop->is_dead()) continue;
		layered.push_back({foot_y(troop.get()), troop.get()});
	}
	std::stable_sort(layered.begin(), layered.end(), [](Layered const &a, Layered const &b) {
		return a.y > b.y;
	});

	if (bar_vao_ != 0) {
		std::vector< ColorVertex > shadows;

		std::set< Troop const * > attack_targets;
		std::set< std::pair<float, float> > move_targets;
		for (auto &troop : World::get_world()->troops) {
			if (!troop || !troop->is_selected()) continue;
			Order const &order = troop->get_order();
			if (order.type == OrderType::Attack) {
				auto target = order.attack_target.lock();
				attack_targets.insert(target.get());
			} else if (order.type == OrderType::Move) {
				move_targets.insert(std::make_pair(order.move_target.x, order.move_target.y));
			}
		}

		for (auto const &layer : layered) {
			Troop *troop = layer.troop;
			CharacterAnim const *anim = find_anim(troop->get_name(), troop->get_team());
			if (anim == nullptr || !anim->walk.ready()) continue;
			AnimClip const &clip = anim->clip_for(troop->get_pose());
			glm::vec2 half = clip.half;
			glm::vec2 center = anim->sprite_center(troop->get_position(), troop->get_pose(), troop->faces_left());

			glm::u8vec3 color;
			if (attack_targets.contains(troop))
				color = glm::u8vec3(255, 0, 0);
			else if (troop->is_selected())
				color = glm::u8vec3(255, 215, 0);
			else
				color = glm::u8vec3(18, 10, 6);
			float shadow_scale = 1.0f;
			if (troop->is_sprouting()) {
				float t = std::clamp(troop->sprout_progress(), 0.0f, 1.0f);
				shadow_scale = 1.0f - (1.0f - t) * (1.0f - t);
			}
			add_foot_shadow(shadows, center, half, color, shadow_scale);
		}
		for (auto target : move_targets) {
			add_foot_shadow(shadows, glm::vec2(target.first, target.second), glm::vec2(0.0f), glm::u8vec3(255, 0, 0));
		}
		if (command_feedback_timer_ > 0.0f && command_feedback_type_ != OrderType::None) {
			float progress = 1.0f - command_feedback_timer_ / 0.75f;
			uint8_t alpha = uint8_t(std::lround(220.0f * (1.0f - progress)));
			glm::u8vec4 color = command_feedback_type_ == OrderType::Attack
				? glm::u8vec4(255, 112, 52, alpha)
				: glm::u8vec4(92, 206, 255, alpha);
			add_command_ring(shadows, command_feedback_position_, 0.35f + 0.45f * progress, 0.10f, color);
		}

		if (!shadows.empty()) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
			glBufferData(GL_ARRAY_BUFFER, shadows.size() * sizeof(ColorVertex), shadows.data(), GL_DYNAMIC_DRAW);
			glUseProgram(color_program->program);
			glBindVertexArray(bar_vao_);
			glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip_from_world));
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)shadows.size());
			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glUseProgram(0);
		}
	}

	struct SpriteVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
		glm::vec2 TexCoord;
	};
	static_assert(sizeof(SpriteVertex) == sizeof(glm::vec3) + sizeof(glm::u8vec4) + sizeof(glm::vec2));

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glUseProgram(color_texture_program->program);
	glActiveTexture(GL_TEXTURE0);
	glBindVertexArray(troop_vao_);
	glBindBuffer(GL_ARRAY_BUFFER, troop_vbo_);
	glUniformMatrix4fv(color_texture_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip_from_world));

	glm::u8vec4 white(255, 255, 255, 255);
	struct SpriteQuad {
		float y = 0.0f;
		GLuint tex = 0;
		SpriteVertex verts[6];
	};
	std::vector< SpriteQuad > quads;
	quads.reserve(layered.size() + World::get_world()->projectiles.size() + World::get_world()->water_drops.size());
	auto push_quad = [&](float y, GLuint tex, glm::vec2 bl, glm::vec2 tr, float u0, float u1, float v0, float v1, glm::u8vec4 color) {
		SpriteQuad quad;
		quad.y = y;
		quad.tex = tex;
		quad.verts[0] = {glm::vec3(bl.x, bl.y, 0.0f), color, glm::vec2(u0, v0)};
		quad.verts[1] = {glm::vec3(tr.x, bl.y, 0.0f), color, glm::vec2(u1, v0)};
		quad.verts[2] = {glm::vec3(tr.x, tr.y, 0.0f), color, glm::vec2(u1, v1)};
		quad.verts[3] = {glm::vec3(bl.x, bl.y, 0.0f), color, glm::vec2(u0, v0)};
		quad.verts[4] = {glm::vec3(tr.x, tr.y, 0.0f), color, glm::vec2(u1, v1)};
		quad.verts[5] = {glm::vec3(bl.x, tr.y, 0.0f), color, glm::vec2(u0, v1)};
		quads.push_back(quad);
	};
	for (auto const &layer : layered) {
		Troop *troop = layer.troop;
		CharacterAnim const *anim = find_anim(troop->get_name(), troop->get_team());
		if (anim == nullptr) continue;
		bool attacking = anim->attacking_pose(troop->get_pose());
		AnimClip const &clip = anim->clip_for(troop->get_pose());
		if (!clip.ready()) continue;
		float anim_time = attacking ? troop->get_attack_time() : troop->get_walk_time();
		if (attacking && troop->get_attack_rate() > 1e-4f
			&& (troop->get_name() == "BananaRanged" || troop->get_name() == "CherryBrawler"))
			anim_time *= float(clip.count()) / (troop->get_attack_rate() * 12.0f);
		int frame = anim_frame(anim_time, clip.count());
		if (clip.frames[(size_t)frame] == 0) continue;
		bool face_left = troop->faces_left();
		glm::vec2 c = anim->sprite_center(troop->get_position(), troop->get_pose(), face_left);
		bool flying = troop->get_data_asset() != nullptr && troop->get_data_asset()->is_flying;
		float grow = 1.0f;
		if (troop->is_sprouting()) {
			float t = std::clamp(troop->sprout_progress(), 0.0f, 1.0f);
			grow = 1.0f - (1.0f - t) * (1.0f - t);
		}
		float u0 = clip.uv_min.x;
		float u1 = clip.uv_max.x;
		if (anim->mirrored(face_left)) std::swap(u0, u1);
		glm::vec2 bl = c - clip.half;
		glm::vec2 tr = c + clip.half;
		float v0 = clip.uv_min.y;
		float v1 = clip.uv_max.y;
		if (flying) {
			// Oranges drop in whole, from above their hover height down onto it.
			c.y += flight_altitude + drop_lift(troop);
			bl = c - clip.half;
			tr = c + clip.half;
		} else if (grow < 1.0f) {
			// The head clears the ground first. The quad then grows upward
			// until the feet reach the ground and the whole body is visible.
			if (grow < 0.02f) continue;
			float feet = bl.y;
			float height = tr.y - feet;
			bl.y = feet;
			tr.y = feet + height * grow;
			v0 = v1 - (v1 - clip.uv_min.y) * grow;
		}
		push_quad(layer.y, clip.frames[(size_t)frame], bl, tr, u0, u1, v0, v1, white);
	}
	if (projectile_tex_ != 0) {
		for (auto const &projectile : World::get_world()->projectiles) {
			if (!projectile || projectile->is_inactive()) continue;
			glm::vec2 c = projectile->get_position() + glm::vec2(0.0f, 0.45f);
			float u0 = projectile_uv_min_.x;
			float u1 = projectile_uv_max_.x;
			if (projectile->get_velocity().x < 0.0f) std::swap(u0, u1);
			push_quad(projectile->get_position().y, projectile_tex_, c - projectile_half_, c + projectile_half_, u0, u1, projectile_uv_min_.y, projectile_uv_max_.y, white);
		}
	}
	if (water_tex_ != 0) {
		for (auto const &drop : World::get_world()->water_drops) {
			if (!drop) continue;
			if (drop->is_seed) continue;
			glm::vec2 c = drop->position + glm::vec2(0.0f, 0.45f);
			float y = c.y - water_half_.y;
			if (drop->being_carried) {
				for (auto const &troop : World::get_world()->troops) {
					Collector *collector = dynamic_cast<Collector *>(troop.get());
					if (collector == nullptr) continue;
					auto held = collector->carried_drop();
					if (held.get() != drop.get()) continue;
					y = foot_y(troop.get());
					break;
				}
			}
			push_quad(y, water_tex_, c - water_half_, c + water_half_, water_uv_min_.x, water_uv_max_.x, water_uv_min_.y, water_uv_max_.y, white);
		}
	}
	if (seed_tex_ != 0) {
		for (auto const &drop : World::get_world()->water_drops) {
			if (!drop) continue;
			if (!drop->is_seed) continue;
			glm::vec2 c = drop->position + glm::vec2(0.0f, 0.45f);
			float y = c.y - seed_half_.y;
			if (drop->being_carried) {
				for (auto const &troop : World::get_world()->troops) {
					Collector *collector = dynamic_cast<Collector *>(troop.get());
					if (collector == nullptr) continue;
					auto held = collector->carried_drop();
					if (held.get() != drop.get()) continue;
					y = foot_y(troop.get());
					break;
				}
			}
			push_quad(y, seed_tex_, c - seed_half_, c + seed_half_, seed_uv_min_.x, seed_uv_max_.x, seed_uv_min_.y, seed_uv_max_.y, white);
		}
	}
	std::stable_sort(quads.begin(), quads.end(), [](SpriteQuad const &a, SpriteQuad const &b) {
		return a.y > b.y;
	});
	for (size_t i = 0; i < quads.size();) {
		size_t j = i + 1;
		while (j < quads.size() && quads[j].tex == quads[i].tex) ++j;
		std::vector< SpriteVertex > verts;
		verts.reserve((j - i) * 6);
		for (size_t k = i; k < j; ++k) verts.insert(verts.end(), quads[k].verts, quads[k].verts + 6);
		glBindTexture(GL_TEXTURE_2D, quads[i].tex);
		glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(SpriteVertex), verts.data(), GL_DYNAMIC_DRAW);
		glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
		i = j;
	}

	glBindVertexArray(0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);

	if (bar_vao_ != 0) {
		struct ColorVertex {
			glm::vec3 Position;
			glm::u8vec4 Color;
		};
		std::vector< ColorVertex > bars;
		auto quad = [&](glm::vec2 bl, glm::vec2 tr, glm::u8vec4 color) {
			bars.push_back({glm::vec3(bl.x, bl.y, 0.0f), color});
			bars.push_back({glm::vec3(tr.x, bl.y, 0.0f), color});
			bars.push_back({glm::vec3(tr.x, tr.y, 0.0f), color});
			bars.push_back({glm::vec3(bl.x, bl.y, 0.0f), color});
			bars.push_back({glm::vec3(tr.x, tr.y, 0.0f), color});
			bars.push_back({glm::vec3(bl.x, tr.y, 0.0f), color});
		};
		glm::u8vec4 track(36, 22, 18, 230);
		for (auto const &layer : layered) {
			Troop *troop = layer.troop;
			Team team = troop->get_team();
			if (team != Team::BLUE && team != Team::RED && team != Team::TREE && team != Team::ENEMY_TREE) continue;
			if (troop->is_sprouting()) continue;
			int max_hp = troop->get_max_health();
			int hp = troop->get_health();
			if (max_hp <= 0 || hp >= max_hp) continue;
			float filled = std::clamp(float(hp) / float(max_hp), 0.0f, 1.0f);
			CharacterAnim const *anim = find_anim(troop->get_name(), troop->get_team());
			glm::vec2 half = glm::vec2(0.7f);
			glm::vec2 c = troop->get_position();
			if (anim != nullptr && anim->walk.ready()) {
				half = anim->clip_for(troop->get_pose()).half;
				c = anim->sprite_center(c, troop->get_pose(), troop->faces_left());
				if (troop->get_data_asset() != nullptr && troop->get_data_asset()->is_flying) c.y += flight_altitude;
			} else if (team == Team::TREE || team == Team::ENEMY_TREE) {
				half = glm::vec2(1.6f);
			}
			float width = std::max(half.x * 1.55f, 0.9f);
			float height = 0.14f;
			float y = c.y + half.y + 0.08f;
			glm::vec2 bg0(c.x - width * 0.5f - 0.04f, y - 0.035f);
			glm::vec2 bg1(c.x + width * 0.5f + 0.04f, y + height + 0.035f);
			quad(bg0, bg1, track);
			if (filled <= 0.0f) continue;
			glm::u8vec4 fill(
				(uint8_t)std::lround(glm::mix(188.0f, 58.0f, filled)),
				(uint8_t)std::lround(glm::mix(40.0f, 164.0f, filled)),
				(uint8_t)std::lround(glm::mix(34.0f, 46.0f, filled)),
				255
			);
			quad(glm::vec2(c.x - width * 0.5f, y), glm::vec2(c.x - width * 0.5f + width * filled, y + height), fill);
		}
		if (!bars.empty()) {
			glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
			glBufferData(GL_ARRAY_BUFFER, bars.size() * sizeof(ColorVertex), bars.data(), GL_DYNAMIC_DRAW);
			glUseProgram(color_program->program);
			glBindVertexArray(bar_vao_);
			glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip_from_world));
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)bars.size());
			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glUseProgram(0);
		}
	}

	glDisable(GL_BLEND);
}

void PlayMode::draw_sprite(glm::mat4 const &clip, glm::vec2 center, glm::vec2 half, glm::u8vec4 color, GLuint tex, glm::vec2 uv_min, glm::vec2 uv_max) {
	if (tex == 0 || troop_vao_ == 0) return;
	struct SpriteVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
		glm::vec2 TexCoord;
	};
	glm::vec2 bl = center - half;
	glm::vec2 tr = center + half;
	SpriteVertex quad[6] = {
		{glm::vec3(bl.x, bl.y, 0.0f), color, glm::vec2(uv_min.x, uv_min.y)},
		{glm::vec3(tr.x, bl.y, 0.0f), color, glm::vec2(uv_max.x, uv_min.y)},
		{glm::vec3(tr.x, tr.y, 0.0f), color, glm::vec2(uv_max.x, uv_max.y)},
		{glm::vec3(bl.x, bl.y, 0.0f), color, glm::vec2(uv_min.x, uv_min.y)},
		{glm::vec3(tr.x, tr.y, 0.0f), color, glm::vec2(uv_max.x, uv_max.y)},
		{glm::vec3(bl.x, tr.y, 0.0f), color, glm::vec2(uv_min.x, uv_max.y)},
	};
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, troop_vbo_);
	glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_DYNAMIC_DRAW);
	glUseProgram(color_texture_program->program);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, tex);
	glBindVertexArray(troop_vao_);
	glUniformMatrix4fv(color_texture_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(clip));
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glBindVertexArray(0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	glDisable(GL_BLEND);
}

TroopDataAsset const *PlayMode::asset_for(std::string const &name) const {
	if (name == base_data.cherry.name) return &base_data.cherry;
	if (name == base_data.banana.name) return &base_data.banana;
	if (name == base_data.pineapple.name) return &base_data.pineapple;
	if (name == base_data.orange.name) return &base_data.orange;
	if (name == base_data.blueberry.name) return &base_data.blueberry;
	if (name == base_data.tree.name) return &base_data.tree;
	return nullptr;
}

void PlayMode::draw_troop_description() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;

	TroopDataAsset const *asset = nullptr;
	int hovered = hovered_bar_slot();
	int index = 0;
	for (auto const &anim : characters_) {
		if (!anim.show_in_bar) continue;
		if (index == hovered) {
			asset = asset_for(anim.troop_name);
			break;
		}
		++index;
	}
	if (asset == nullptr || (asset->label.empty() && asset->description.empty())) return;

	std::string title = asset->label;
	std::string body = asset->description;

	std::string first = body;
	std::string second;
	size_t split = first.find('\n');
	if (split != std::string::npos) {
		second = first.substr(split + 1);
		first = first.substr(0, split);
	}
	int resources = World::get_world()->get_player_resources();
	bool affordable = resources >= asset->resource_cost;
	std::string status = affordable ? "Ready to deploy" : "Need " + std::to_string(asset->resource_cost - resources) + " more water.";

	float title_px = float(window_size.y) * 0.034f;
	float body_px = float(window_size.y) * 0.026f;
	float pad = body_px * 0.7f;
	float gap = body_px * 0.28f;
	auto text_px = [&](std::string const &text, float line_px) {
		if (text.empty() || ui_font->pixel_height == 0) return 0.0f;
		float advance = 0.0f;
		ui_font->layout(text, &advance);
		return advance * (line_px / float(ui_font->pixel_height));
	};
	float card_w = std::max(text_px(title, title_px), std::max({text_px(first, body_px), text_px(second, body_px), text_px(status, body_px)})) + pad * 2.0f;
	float card_h = pad + title_px + gap + body_px;
	if (!second.empty()) card_h += gap + body_px;
	card_h += gap + body_px + pad;

	float px_w = 2.0f / float(window_size.x);
	float px_h = 2.0f / float(window_size.y);
	float gap_px = 14.0f;
	float left = mouse.x + gap_px;
	float top_px = mouse.y - gap_px - card_h;
	if (left + card_w > float(window_size.x) - 8.0f) left = mouse.x - gap_px - card_w;
	if (top_px < 8.0f) top_px = mouse.y + gap_px;
	left = std::clamp(left, 8.0f, std::max(8.0f, float(window_size.x) - card_w - 8.0f));
	top_px = std::clamp(top_px, 8.0f, std::max(8.0f, float(window_size.y) - card_h - 8.0f));

	glm::vec2 card_min(-1.0f + left * px_w, 1.0f - (top_px + card_h) * px_h);
	glm::vec2 card_max(-1.0f + (left + card_w) * px_w, 1.0f - top_px * px_h);

	struct ColorVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};
	auto quad = [](glm::vec2 mn, glm::vec2 mx, glm::u8vec4 color, ColorVertex *out) {
		out[0] = {glm::vec3(mn, 0.0f), color};
		out[1] = {glm::vec3(mx.x, mn.y, 0.0f), color};
		out[2] = {glm::vec3(mx, 0.0f), color};
		out[3] = {glm::vec3(mn, 0.0f), color};
		out[4] = {glm::vec3(mx, 0.0f), color};
		out[5] = {glm::vec3(mn.x, mx.y, 0.0f), color};
	};
	ColorVertex card[12];
	float border = 3.0f;
	quad(card_min - glm::vec2(border * px_w, border * px_h), card_max + glm::vec2(border * px_w, border * px_h), glm::u8vec4(92, 48, 28, 150), card);
	quad(card_min, card_max, glm::u8vec4(248, 236, 204, 170), card + 6);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, sizeof(card), card, GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, 12);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);

	{
		TextRenderer renderer(glm::mat4(1.0f));
		auto draw_line = [&](std::string const &text, float y_px, float line_px, glm::u8vec4 color) {
			if (text.empty()) return;
			float scale = line_px / float(ui_font->pixel_height);
			glm::vec3 anchor(
				-1.0f + (left + pad) * px_w,
				1.0f - (y_px + line_px) * px_h,
				0.0f
			);
			renderer.draw_text(*ui_font, text, anchor, glm::vec3(scale * px_w, 0.0f, 0.0f), glm::vec3(0.0f, scale * px_h, 0.0f), color);
		};
		float y = top_px + pad;
		draw_line(title, y, title_px, glm::u8vec4(176, 48, 40, 255));
		y += title_px + gap;
		draw_line(first, y, body_px, glm::u8vec4(27, 16, 18, 255));
		y += body_px;
		if (!second.empty()) {
			y += gap;
			draw_line(second, y, body_px, glm::u8vec4(27, 16, 18, 255));
			y += body_px;
		}
		y += gap;
		draw_line(status, y, body_px, affordable ? glm::u8vec4(50, 112, 62, 255) : glm::u8vec4(180, 52, 40, 255));
	}
	glDisable(GL_BLEND);
}

// Counts living fighters on each side; the trees are bases, so they aren't included.
void PlayMode::draw_unit_stats() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;

	int blues = 0;
	int reds = 0;
	for (auto const &troop : World::get_world()->troops) {
		if (!troop || troop->is_dead()) continue;
		if (troop->get_team() == Team::BLUE) ++blues;
		else if (troop->get_team() == Team::RED) ++reds;
	}

	float text_px = float(window_size.y) * 0.034f;
	float margin_px = text_px * 0.55f;
	float row_px = text_px * 1.55f;
	auto chip_center = [&](int index) {
		float x = margin_px;
		float y = margin_px + text_px * 0.5f + row_px * float(index);
		return glm::vec2(
			(x / float(window_size.x)) * 2.0f - 1.0f,
			1.0f - (y / float(window_size.y)) * 2.0f
		);
	};

	struct Chip {
		std::string text;
		glm::vec2 anchor_left;
		glm::u8vec4 fill;
	};
	Chip chips[2] = {
		{"BLUE " + std::to_string(blues), chip_center(0), glm::u8vec4(36, 84, 176, 235)},
		{"RED " + std::to_string(reds), chip_center(1), glm::u8vec4(176, 42, 48, 235)},
	};

	float px_w = 2.0f / float(window_size.x);
	float px_h = 2.0f / float(window_size.y);
	float scale = text_px / float(ui_font->pixel_height);
	float pad_x = text_px * 0.42f;
	float pad_y = text_px * 0.22f;
	std::vector< ColorVertex > chips_mesh;
	glm::vec3 anchors[2];
	for (int i = 0; i < 2; ++i) {
		float advance = 0.0f;
		ui_font->layout(chips[i].text, &advance);
		float text_w = advance * scale;
		float left = chips[i].anchor_left.x;
		float cy = chips[i].anchor_left.y;
		glm::vec2 mn(left - pad_x * px_w, cy - (text_px * 0.5f + pad_y) * px_h);
		glm::vec2 mx(left + (text_w + pad_x) * px_w, cy + (text_px * 0.5f + pad_y) * px_h);
		add_round_rect(chips_mesh, mn, mx, pad_y * px_w, pad_y * px_h, glm::u8vec4(27, 16, 18, 255));
		float inset = text_px * 0.06f;
		add_round_rect(chips_mesh,
			mn + glm::vec2(inset * px_w, inset * px_h),
			mx - glm::vec2(inset * px_w, inset * px_h),
			pad_y * px_w, pad_y * px_h, chips[i].fill);
		anchors[i] = glm::vec3(left, cy - kFontCapCenter * text_px * px_h, 0.0f);
	}

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, chips_mesh.size() * sizeof(ColorVertex), chips_mesh.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)chips_mesh.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	{
		TextRenderer renderer(glm::mat4(1.0f));
		glm::vec3 x_axis(scale * px_w, 0.0f, 0.0f);
		glm::vec3 y_axis(0.0f, scale * px_h, 0.0f);
		glm::u8vec4 cream(255, 236, 196, 255);
		renderer.draw_text(*ui_font, chips[0].text, anchors[0], x_axis, y_axis, cream);
		renderer.draw_text(*ui_font, chips[1].text, anchors[1], x_axis, y_axis, cream);
	}
	glDisable(GL_BLEND);
}

std::string match_clock_text(float seconds) {
	int total = std::max(0, (int)std::floor(seconds));
	int minutes = total / 60;
	int secs = total % 60;
	return std::to_string(minutes) + ":" + (secs < 10 ? "0" : "") + std::to_string(secs);
}

void PlayMode::draw_match_clock() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;

	std::string text = match_clock_text(played_seconds_);
	float text_px = float(window_size.y) * 0.04f;
	float advance = 0.0f;
	ui_font->layout(text, &advance);
	float scale = text_px / float(ui_font->pixel_height);
	float text_w = advance * scale;
	float pad_x = text_px * 0.55f;
	float pad_y = text_px * 0.28f;
	float px_w = 2.0f / float(window_size.x);
	float px_h = 2.0f / float(window_size.y);
	float top = text_px * 0.45f;
	float cy = 1.0f - (top + text_px * 0.5f) * px_h;
	glm::vec2 mn(-(text_w * 0.5f + pad_x) * px_w, cy - (text_px * 0.5f + pad_y) * px_h);
	glm::vec2 mx( (text_w * 0.5f + pad_x) * px_w, cy + (text_px * 0.5f + pad_y) * px_h);

	glm::u8vec4 fill(236, 222, 186, 235);
	glm::u8vec4 glyph(27, 16, 18, 255);
	std::vector< ColorVertex > mesh;
	add_round_rect(mesh, mn, mx, pad_y * px_w, pad_y * px_h, glm::u8vec4(27, 16, 18, 255));
	float inset = text_px * 0.06f;
	add_round_rect(mesh, mn + glm::vec2(inset * px_w, inset * px_h), mx - glm::vec2(inset * px_w, inset * px_h), pad_y * px_w, pad_y * px_h, fill);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(ColorVertex), mesh.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)mesh.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	{
		TextRenderer renderer(glm::mat4(1.0f));
		glm::vec3 anchor(-0.5f * text_w * px_w, cy - kFontCapCenter * text_px * px_h, 0.0f);
		renderer.draw_text(*ui_font, text, anchor, glm::vec3(scale * px_w, 0.0f, 0.0f), glm::vec3(0.0f, scale * px_h, 0.0f), glyph);
	}
	glDisable(GL_BLEND);
}

void PlayMode::draw_victory_overlay() {
	draw_end_overlay("VICTORY!", glm::u8vec4(255, 214, 96, 255));
}

void PlayMode::draw_defeat_overlay() {
	draw_end_overlay("DEFEAT!", glm::u8vec4(214, 64, 48, 255));
}

void PlayMode::draw_end_overlay(std::string const &label, glm::u8vec4 color, std::string const &detail) {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;

	glm::u8vec4 dim(12, 6, 4, 150);
	ColorVertex screen[6] = {
		{glm::vec3(-1.0f, -1.0f, 0.0f), dim},
		{glm::vec3(1.0f, -1.0f, 0.0f), dim},
		{glm::vec3(1.0f, 1.0f, 0.0f), dim},
		{glm::vec3(-1.0f, -1.0f, 0.0f), dim},
		{glm::vec3(1.0f, 1.0f, 0.0f), dim},
		{glm::vec3(-1.0f, 1.0f, 0.0f), dim},
	};

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, sizeof(screen), screen, GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, 6);

	// Same buttons as the title screen: lift on hover, press down while held.
	auto lift = [&](int which) {
		if (end_hover_ != which) return glm::vec2(0.0f);
		return end_pressed_ == which ? glm::vec2(0.0f, -0.012f) : glm::vec2(0.0f, 0.012f);
	};
	UiDraw::Mesh buttons;
	UiDraw::paint_button(buttons, kEndRestartCenter, kEndButtonHalf, lift(0),
		end_hover_ == 0 ? UiDraw::kCherryLight : UiDraw::kCherry);
	UiDraw::paint_button(buttons, kEndTitleCenter, kEndButtonHalf, lift(1),
		end_hover_ == 1 ? UiDraw::kPaperLight : UiDraw::kPaperShade);
	glm::mat4 ui_to_clip = clip_from_ui(window_size);
	glBufferData(GL_ARRAY_BUFFER, buttons.size() * sizeof(UiDraw::Vertex), buttons.data(), GL_DYNAMIC_DRAW);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(ui_to_clip));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)buttons.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);

	float px_w = 2.0f / float(window_size.x);
	float px_h = 2.0f / float(window_size.y);
	float line_px = float(window_size.y) * 0.18f;
	float scale = line_px / float(title_font->pixel_height);
	glm::vec3 x_axis(scale * px_w, 0.0f, 0.0f);
	glm::vec3 y_axis(0.0f, scale * px_h, 0.0f);
	float advance = 0.0f;
	title_font->layout(label, &advance);
	glm::vec3 anchor(-0.5f * advance * scale * px_w, kEndRaise - kFontCapCenter * line_px * px_h, 0.0f);

	{
		TextRenderer renderer(glm::mat4(1.0f));
		renderer.draw_text(*title_font, label, anchor + glm::vec3(4.0f * px_w, -4.0f * px_h, 0.0f), x_axis, y_axis, glm::u8vec4(27, 16, 18, 255));
		// The font has one regular weight; a few offset copies make the headline read as bold.
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dx = -1; dx <= 1; ++dx) {
				renderer.draw_text(*title_font, label, anchor + glm::vec3(float(dx) * 1.5f * px_w, float(dy) * 1.5f * px_h, 0.0f), x_axis, y_axis, color);
			}
		}

		if (!detail.empty()) {
			float detail_h = 0.055f;
			float detail_advance = 0.0f;
			ui_font->layout(detail, &detail_advance);
			float detail_px = (detail_h * 0.5f * float(window_size.y)) / float(ui_font->pixel_height);
			float detail_sx = detail_px * px_w;
			float detail_sy = detail_px * px_h;
			glm::vec3 detail_at(
				-0.5f * detail_advance * detail_sx,
				-0.28f + kEndRaise - kFontCapCenter * detail_h,
				0.0f
			);
			renderer.draw_text(*ui_font, detail, detail_at, glm::vec3(detail_sx, 0.0f, 0.0f), glm::vec3(0.0f, detail_sy, 0.0f), glm::u8vec4(255, 236, 196, 255));
		}
	}
	{
		TextRenderer renderer(ui_to_clip);
		UiDraw::draw_bold_text(renderer, *ui_font, "RESTART", kEndRestartCenter + lift(0), 0.07f, 0.002f, UiDraw::kCream);
		UiDraw::draw_bold_text(renderer, *ui_font, "TITLE", kEndTitleCenter + lift(1), 0.07f, 0.002f, UiDraw::kInk);
	}
	glDisable(GL_BLEND);
}

void PlayMode::draw_gear_button() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;
	GearPlace g = gear_place(window_size);
	float r = g.radius;

	// Built in window pixels (y down), then mapped to clip space so the gear stays round on any window.
	// It rises a little on hover and sinks while held, like the title screen's buttons.
	glm::vec2 lift(0.0f);
	if (gear_hover_) lift.y = gear_pressed_ ? r * 0.06f : -r * 0.08f;
	glm::vec2 c = g.center + lift;
	glm::vec2 shadow_at = g.center + glm::vec2(0.0f, r * 0.14f);
	constexpr int teeth = 8;
	float root = r * 0.74f;

	UiDraw::Mesh mesh;
	UiDraw::paint_polygon(mesh, UiDraw::gear(shadow_at, r, root, teeth), UiDraw::kInk);
	auto body = UiDraw::gear(c, r, root, teeth);
	UiDraw::paint_polygon(mesh, body, gear_hover_ ? UiDraw::kPaperLight : UiDraw::kPaperShade);
	UiDraw::paint_outline(mesh, body, r * 0.12f, UiDraw::kInk, true);
	UiDraw::paint_polygon(mesh, UiDraw::circle(c, r * 0.30f, 20), UiDraw::kInk);

	for (UiDraw::Vertex &v : mesh) {
		v.Position.x = (v.Position.x / float(window_size.x)) * 2.0f - 1.0f;
		v.Position.y = 1.0f - (v.Position.y / float(window_size.y)) * 2.0f;
	}

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(UiDraw::Vertex), mesh.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, (GLsizei)mesh.size());
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	glDisable(GL_BLEND);
}

void PlayMode::draw_upgrade_view(glm::mat4 const &clip) {
	if (bar_vao_ == 0) return;
	float alpha = 255.0f * upgrade_t;

	struct ColorVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};
	glm::u8vec4 black(0, 0, 0, alpha);
	std::vector< ColorVertex > verts;
	auto rect = [&](glm::vec2 mn, glm::vec2 mx, glm::u8vec4 color) {
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mx.y, 0.0f), color});
	};

	rect(glm::vec2(-1.0f), glm::vec2(1.0f), black);

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ColorVertex), verts.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size()));
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	glDisable(GL_BLEND);

	glm::vec2 tree = World::get_world()->map.base_center(false);
	float tree_top = tree.y + World::get_world()->map.base_half().y;
	glm::vec2 img_bl(tree.x - 1920.0f / roots_px_per_unit, tree_top - 1620.0f / roots_px_per_unit);
	glm::u8vec4 tint(255, 255, 255, alpha);
	for (auto const &root : roots) {
		if (! root.unlocked) continue;
		glm::vec2 mn = img_bl + root.mn;
		glm::vec2 mx = img_bl + root.mx;
		draw_sprite(clip, 0.5f * (mn + mx), 0.5f * (mx - mn), tint, root.tex, glm::vec2(0.0f), glm::vec2(1.0f));
	}

	static char const *troops[] = {
		"CherryBrawler",
		"BananaRanged",
		"PineappleHealer",
		"OrangeFlyer",
		"BlueberryCollector"
	};
	static glm::vec2 const positions[] = {
		glm::vec2(412, 1000),
		glm::vec2(1237, 978),
		glm::vec2(1935, 935),
		glm::vec2(2558, 1006),
		glm::vec2(3132, 989)
	};

	for (size_t i = 0; i < std::size(troops); i++) {
		CharacterAnim const *anim = find_anim(troops[i], Team::BLUE);
		glm::vec2 half = anim->walk.half * (0.5f * upgrade_troop_size / anim->walk.half.y);
		glm::vec2 foot = img_bl + glm::vec2(positions[i].x, 1620.0f - positions[i].y) / roots_px_per_unit;
		draw_sprite(clip, foot + glm::vec2(0.0f, half.y), half, tint, anim->walk.frames[0], anim->walk.uv_min, anim->walk.uv_max);
	}

	for (size_t i = 0; i < roots.size(); i++) {
		RootPiece const &root = roots[i];
		if (root.has_button) {
			float grow = (int(i) == upgrade_hover && !root.unlocked) ? 1.15f : 1.0f;
			uint8_t shade = root.unlocked ? 255 : 120;
			glm::u8vec4 button_tint(shade, shade, shade, alpha);
			draw_sprite(clip, img_bl + root.button_px, root.icon_half * grow, button_tint, root.button_tex, root.button_uv_min, root.button_uv_max);
		}
	}

	World::get_world()->map.draw_bases(clip);
}

// Drawn in the map viewport's clip space, so the bottom bar stays undimmed.
void PlayMode::draw_pause_overlay() {
	if (bar_vao_ == 0) return;

	struct ColorVertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};
	std::vector< ColorVertex > verts;
	auto rect = [&](glm::vec2 mn, glm::vec2 mx, glm::u8vec4 color) {
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mn.y, 0.0f), color});
		verts.push_back({glm::vec3(mx.x, mx.y, 0.0f), color});
		verts.push_back({glm::vec3(mn.x, mx.y, 0.0f), color});
	};

	// Two-bar pause icon, top center. Widths are divided by aspect so it isn't stretched.
	float aspect = map_aspect();
	glm::vec2 half(0.03f / aspect, 0.08f);
	float offset = 0.055f / aspect;
	float icon_y = 0.84f;
	glm::vec2 shadow(0.008f / aspect, -0.008f);
	for (float side : {-1.0f, 1.0f}) {
		glm::vec2 c(side * offset, icon_y);
		rect(c - half + shadow, c + half + shadow, glm::u8vec4(27, 16, 18, 200));
		rect(c - half, c + half, glm::u8vec4(255, 236, 196, 255));
	}

	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(ColorVertex), verts.data(), GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size()));
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
	glDisable(GL_BLEND);
}

float PlayMode::drop_icon_aspect() const {
	if (water_half_.y <= 1e-4f) return 0.72f;
	return water_half_.x / water_half_.y;
}

void PlayMode::draw_bar() {
	if (bar_vao_ == 0 || window_size.x == 0 || window_size.y == 0) return;

	float y1 = -1.0f + 2.0f * bar_frac_;
	glm::u8vec4 wood(96, 62, 40, 255);
	glm::u8vec4 lip(214, 176, 122, 255);
	ColorVertex panel[12] = {
		{glm::vec3(-1.0f, -1.0f, 0.0f), wood},
		{glm::vec3(1.0f, -1.0f, 0.0f), wood},
		{glm::vec3(1.0f, y1, 0.0f), wood},
		{glm::vec3(-1.0f, -1.0f, 0.0f), wood},
		{glm::vec3(1.0f, y1, 0.0f), wood},
		{glm::vec3(-1.0f, y1, 0.0f), wood},
		{glm::vec3(-1.0f, y1 - 0.012f, 0.0f), lip},
		{glm::vec3(1.0f, y1 - 0.012f, 0.0f), lip},
		{glm::vec3(1.0f, y1, 0.0f), lip},
		{glm::vec3(-1.0f, y1 - 0.012f, 0.0f), lip},
		{glm::vec3(1.0f, y1, 0.0f), lip},
		{glm::vec3(-1.0f, y1, 0.0f), lip},
	};

	BarPlaces place = bar_places(window_size, bar_frac_, drop_icon_aspect());
	float side = place.side;
	auto ndc_x = [&](float x) { return (x / float(window_size.x)) * 2.0f - 1.0f; };
	auto ndc_y = [&](float y) { return 1.0f - (y / float(window_size.y)) * 2.0f; };
	auto ndc_w = [&](float px) { return px / float(window_size.x) * 2.0f; };
	auto ndc_h = [&](float px) { return px / float(window_size.y) * 2.0f; };
	int resources = World::get_world()->get_player_resources();
	float rad_px = side * 0.18f;
	int hovered_index = hovered_bar_slot();
	std::vector< ColorVertex > wells;
	int slot_index = 0;
	for (auto const &anim : characters_) {
		if (!anim.show_in_bar) continue;
		float slot_x = bar_slot_x(place, slot_index);
		bool hovered = slot_index == hovered_index;
		++slot_index;
		TroopDataAsset const *asset = asset_for(anim.troop_name);
		bool selected = troop_type_from_name(anim.troop_name) == selected_troop;
		bool affordable = asset == nullptr || resources >= asset->resource_cost;
		float outline = side * (selected ? 0.07f : hovered ? 0.065f : 0.04f);
		glm::vec2 inner_min(ndc_x(slot_x), ndc_y(place.slot_y + side));
		glm::vec2 inner_max(ndc_x(slot_x + side), ndc_y(place.slot_y));
		glm::vec2 outer_min(ndc_x(slot_x - outline), ndc_y(place.slot_y + side + outline));
		glm::vec2 outer_max(ndc_x(slot_x + side + outline), ndc_y(place.slot_y - outline));
		glm::u8vec4 edge = selected ? glm::u8vec4(255, 210, 70, 255)
			: hovered ? glm::u8vec4(255, 236, 196, 255) : glm::u8vec4(27, 16, 18, 255);
		glm::u8vec4 fill = affordable ? glm::u8vec4(62, 38, 24, 255) : glm::u8vec4(38, 26, 20, 255);
		add_round_rect(wells, outer_min, outer_max, ndc_w(rad_px + outline), ndc_h(rad_px + outline), edge);
		add_round_rect(wells, inner_min, inner_max, ndc_w(rad_px), ndc_h(rad_px), fill);
	}

	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
	glBufferData(GL_ARRAY_BUFFER, sizeof(panel), panel, GL_DYNAMIC_DRAW);
	glUseProgram(color_program->program);
	glBindVertexArray(bar_vao_);
	glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
	glDrawArrays(GL_TRIANGLES, 0, 12);
	if (!wells.empty()) {
		glBufferData(GL_ARRAY_BUFFER, wells.size() * sizeof(ColorVertex), wells.data(), GL_DYNAMIC_DRAW);
		glDrawArrays(GL_TRIANGLES, 0, (GLsizei)wells.size());
	}
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);

	// Scale every portrait so its long side matches, then clip anything past the slot.
	constexpr float icon_scale = 1.25f;
	auto cover_slot = [&](glm::vec2 sprite_half) {
		float aspect = sprite_half.x / std::max(sprite_half.y, 1e-4f);
		float icon_w = side * icon_scale;
		float icon_h = side * icon_scale;
		if (aspect >= 1.0f) icon_h = icon_w / aspect;
		else icon_w = icon_h * aspect;
		return glm::vec2(icon_w / float(window_size.x), icon_h / float(window_size.y));
	};
	auto clip_slot = [&](float slot_x) {
		float sx = float(drawable_size.x) / float(std::max(window_size.x, 1u));
		float sy = float(drawable_size.y) / float(std::max(window_size.y, 1u));
		int x = (int)std::floor(slot_x * sx);
		int y = (int)std::floor((float(window_size.y) - (place.slot_y + side)) * sy);
		int w = std::max(1, (int)std::ceil(side * sx));
		int h = std::max(1, (int)std::ceil(side * sy));
		glEnable(GL_SCISSOR_TEST);
		glScissor(x, y, w, h);
	};
	struct CostBadge {
		std::string text;
		glm::vec2 center;
		float height = 0.0f;
		glm::u8vec4 color;
	};
	std::vector< CostBadge > costs;
	std::vector< ColorVertex > badges;
	int icon_index = 0;
	for (auto const &anim : characters_) {
		if (!anim.show_in_bar || !anim.walk.ready()) continue;
		float x = bar_slot_x(place, icon_index);
		++icon_index;
		TroopDataAsset const *asset = asset_for(anim.troop_name);
		bool affordable = asset == nullptr || resources >= asset->resource_cost;
		glm::vec2 icon_center(ndc_x(x + side * 0.5f), ndc_y(place.slot_y + side * 0.5f));
		glm::vec2 icon_half = cover_slot(anim.walk.half);
		// The drawn crop spans 2 * icon_half.x, so this puts the character's weight on the slot's middle.
		icon_center.x -= anim.bar_icon_shift * 2.0f * icon_half.x;
		glm::u8vec4 tint = affordable ? glm::u8vec4(255, 255, 255, 255) : glm::u8vec4(110, 100, 96, 255);
		clip_slot(x);
		draw_sprite(glm::mat4(1.0f), icon_center, icon_half, tint, anim.walk.frames[0], anim.walk.uv_min, anim.walk.uv_max);
		glDisable(GL_SCISSOR_TEST);
		if (asset == nullptr) continue;
		float badge_h = side * 0.32f;
		float badge_w = side * 0.40f;
		float pad = side * 0.07f;
		float bx1 = x + side - pad;
		float by1 = place.slot_y + side - pad;
		glm::vec2 bmin(ndc_x(bx1 - badge_w), ndc_y(by1));
		glm::vec2 bmax(ndc_x(bx1), ndc_y(by1 - badge_h));
		add_round_rect(badges, bmin, bmax, ndc_w(badge_h * 0.35f), ndc_h(badge_h * 0.35f), glm::u8vec4(27, 16, 18, 230));
		costs.push_back(CostBadge{
			std::to_string(asset->resource_cost),
			0.5f * (bmin + bmax),
			ndc_h(badge_h * 0.72f),
			affordable ? glm::u8vec4(255, 236, 196, 255) : glm::u8vec4(170, 130, 120, 255)
		});
	}
	if (!badges.empty()) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
		glBufferData(GL_ARRAY_BUFFER, badges.size() * sizeof(ColorVertex), badges.data(), GL_DYNAMIC_DRAW);
		glUseProgram(color_program->program);
		glBindVertexArray(bar_vao_);
		glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
		glDrawArrays(GL_TRIANGLES, 0, (GLsizei)badges.size());
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glUseProgram(0);
		{
			TextRenderer renderer(glm::mat4(1.0f));
			for (CostBadge const &cost : costs) {
				float advance = 0.0f;
				ui_font->layout(cost.text, &advance);
				float glyph_px = cost.height * 0.5f * float(window_size.y);
				float unit = glyph_px / float(ui_font->pixel_height);
				float sx = unit * 2.0f / float(window_size.x);
				float sy = unit * 2.0f / float(window_size.y);
				glm::vec3 at(cost.center.x - 0.5f * advance * sx, cost.center.y - kFontCapCenter * cost.height, 0.0f);
				renderer.draw_text(*ui_font, cost.text, at, glm::vec3(sx, 0.0f, 0.0f), glm::vec3(0.0f, sy, 0.0f), cost.color);
			}
		}
		glDisable(GL_BLEND);
	}

	float coin_cy = ndc_y(place.coin_cy);
	if (water_tex_ != 0) {
		glm::vec2 drop_center(ndc_x(place.coin_cx), coin_cy);
		glm::vec2 drop_half(ndc_w(place.icon_w * 0.5f), ndc_h(place.icon_h * 0.5f));
		draw_sprite(glm::mat4(1.0f), drop_center, drop_half, glm::u8vec4(0, 0, 0, 255), water_tex_, water_uv_min_, water_uv_max_);

		World *world = World::get_world();
		float interval = std::max(world->regeneration_interval, 1e-4f);
		float timer = std::clamp(world->regeneration_timer, 0.0f, interval);
		float fill = 1.0f - timer / interval;
		float sx = float(drawable_size.x) / float(std::max(window_size.x, 1u));
		float sy = float(drawable_size.y) / float(std::max(window_size.y, 1u));
		float icon_left = place.coin_cx - place.icon_w * 0.5f;
		float icon_bottom = place.coin_cy + place.icon_h * 0.5f;
		int fill_h = (int)std::ceil(fill * place.icon_h * sy);
		if (fill_h > 0) {
			glEnable(GL_SCISSOR_TEST);
			glScissor(
				(int)std::floor(icon_left * sx),
				(int)std::floor((float(window_size.y) - icon_bottom) * sy),
				std::max(1, (int)std::ceil(place.icon_w * sx)),
				fill_h
			);
			draw_sprite(glm::mat4(1.0f), drop_center, drop_half, glm::u8vec4(255, 255, 255, 255), water_tex_, water_uv_min_, water_uv_max_);
			glDisable(GL_SCISSOR_TEST);
		}
	}
	if (seed_tex_ != 0) {
		glm::vec2 seed_center(ndc_x(place.seed_cx), coin_cy);
		glm::vec2 seed_half(ndc_w(place.icon_w * 0.5f), ndc_h(place.icon_h * 0.5f));
		draw_sprite(glm::mat4(1.0f), seed_center, seed_half, glm::u8vec4(255, 255, 255, 255), seed_tex_, seed_uv_min_, seed_uv_max_);
	}

	std::string label = std::to_string(World::get_world()->get_player_resources());
	std::string seed_label = std::to_string(World::get_world()->get_player_seeds());
	float text_h = ndc_h(place.text_h);
	glm::vec3 anchor(ndc_x(place.text_left), coin_cy - kFontCapCenter * text_h, 0.0f);
	glm::vec3 seed_anchor(ndc_x(place.seed_text_left), coin_cy - kFontCapCenter * text_h, 0.0f);
	glm::u8vec4 ink(255, 236, 196, 255);
	float scale_x = ndc_w(place.text_h) / float(ui_font->pixel_height);
	float scale_y = text_h / float(ui_font->pixel_height);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	{
		TextRenderer renderer(glm::mat4(1.0f));
		renderer.draw_text(*ui_font, label, anchor, glm::vec3(scale_x, 0.0f, 0.0f), glm::vec3(0.0f, scale_y, 0.0f), ink);
		renderer.draw_text(*ui_font, seed_label, seed_anchor, glm::vec3(scale_x, 0.0f, 0.0f), glm::vec3(0.0f, scale_y, 0.0f), ink);
	}
	glDisable(GL_BLEND);

	if (practice_ && (lesson_ == 0 || lesson_ == 4 || lesson_ == 5)) {
		int want = 0;
		if (lesson_ == 4) {
			want = -1;
			int index = 0;
			for (auto const &anim : characters_) {
				if (!anim.show_in_bar) continue;
				if (anim.troop_name == "BlueberryCollector" && anim.team == Team::BLUE) {
					want = index;
					break;
				}
				++index;
			}
		}
		slot_index = 0;
		for (auto const &anim : characters_) {
			if (!anim.show_in_bar) continue;
			bool mark_slot = lesson_ != 5 && slot_index == want;
			bool mark_stock = lesson_ == 5 && slot_index == 0;
			if (mark_slot || mark_stock) {
				float x = mark_stock ? (place.coin_cx - place.icon_w * 0.5f) : bar_slot_x(place, slot_index);
				float w = mark_stock ? (place.text_left + place.text_h * 1.6f) - x : side;
				float top = mark_stock ? place.coin_cy - place.icon_h * 0.5f : place.slot_y;
				float bot = mark_stock ? place.coin_cy + place.icon_h * 0.5f : place.slot_y + side;
				float grow = 6.0f + 4.0f * std::sin(time_ * 5.0f);
				glm::vec2 mn(ndc_x(x - grow), ndc_y(bot + grow));
				glm::vec2 mx(ndc_x(x + w + grow), ndc_y(top - grow));
				float t = ndc_w(5.0f);
				ColorVertex frame[24];
				auto edge = [&](int base, glm::vec2 a, glm::vec2 b) {
					glm::u8vec4 gold(255, 210, 70, 255);
					frame[base + 0] = {glm::vec3(a, 0.0f), gold};
					frame[base + 1] = {glm::vec3(b.x, a.y, 0.0f), gold};
					frame[base + 2] = {glm::vec3(b, 0.0f), gold};
					frame[base + 3] = {glm::vec3(a, 0.0f), gold};
					frame[base + 4] = {glm::vec3(b, 0.0f), gold};
					frame[base + 5] = {glm::vec3(a.x, b.y, 0.0f), gold};
				};
				edge(0, mn, glm::vec2(mx.x, mn.y + t));
				edge(6, glm::vec2(mn.x, mx.y - t), mx);
				edge(12, mn, glm::vec2(mn.x + t, mx.y));
				edge(18, glm::vec2(mx.x - t, mn.y), mx);
				glEnable(GL_BLEND);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glBindBuffer(GL_ARRAY_BUFFER, bar_vbo_);
				glBufferData(GL_ARRAY_BUFFER, sizeof(frame), frame, GL_DYNAMIC_DRAW);
				glUseProgram(color_program->program);
				glBindVertexArray(bar_vao_);
				glUniformMatrix4fv(color_program->OBJECT_TO_CLIP_mat4, 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
				glDrawArrays(GL_TRIANGLES, 0, 24);
				glBindVertexArray(0);
				glBindBuffer(GL_ARRAY_BUFFER, 0);
				glUseProgram(0);
				glDisable(GL_BLEND);
				break;
			}
			++slot_index;
		}
	}

	if (dragging_ && !World::get_world()->map.can_place(hover_col, hover_row)) {
		glm::vec2 cursor(ndc_x(mouse.x), ndc_y(mouse.y));
		CharacterAnim const *anim = find_anim(selected_troop_name(selected_troop), Team::BLUE);
		if (anim != nullptr && anim->walk.ready()) {
			float ghost_aspect = anim->walk.half.x / std::max(anim->walk.half.y, 1e-4f);
			float ghost_w = side;
			float ghost_h = side;
			if (anim->fit_bar_icon) {
				if (ghost_aspect >= 1.0f) ghost_h = side / ghost_aspect;
				else ghost_w = side * ghost_aspect;
			}
			glm::vec2 ghost_half(ghost_w / float(window_size.x), ghost_h / float(window_size.y));
			draw_sprite(glm::mat4(1.0f), cursor, ghost_half, glm::u8vec4(255, 255, 255, 210), anim->walk.frames[0], anim->walk.uv_min, anim->walk.uv_max);
		}
	}

	draw_troop_description();
}
