#pragma once

#include "GL.hpp"
#include "Troop.hpp"

#include <glm/glm.hpp>

#include <string>
#include <vector>

// One strip of numbered frames ("prefix1.png", "prefix2.png", ...) sharing a crop.
struct AnimClip {
	std::vector<GLuint> frames;
	glm::vec2 uv_min = glm::vec2(0.0f);
	glm::vec2 uv_max = glm::vec2(1.0f);
	glm::vec2 half = glm::vec2(0.7f);
	glm::vec2 offset = glm::vec2(0.0f);

	bool ready() const { return !frames.empty() && frames[0] != 0; }
	int count() const { return (int)frames.size(); }
};

// Walk and attack clips for the troop created with `troop_name`.
struct CharacterAnim {
	std::string troop_name;
	Team team = Team::BLUE;
	AnimClip walk;
	AnimClip attack; // for the collector this is its collect (pick-up) clip
	AnimClip carry;  // optional: walk while holding something (collector with a water drop)
	// Unflipped frames look toward -x when this is true. Current strips look toward +x.
	bool art_faces_left = false;
	bool show_in_bar = false;
	bool fit_bar_icon = false;
	// Horizontal distance from the walk crop's middle to where the character's weight sits, as a
	// fraction of the crop width. Only set for center_bar_icon rows; the bar icon slides by it.
	float bar_icon_shift = 0.0f;

	// pose: 1 = walk, 2 = attack / collect, 3 = walk while carrying
	bool attacking_pose(unsigned char pose) const { return pose == 2 && attack.ready(); }
	AnimClip const &clip_for(unsigned char pose) const {
		if (pose == 2 && attack.ready()) return attack;
		if (pose == 3 && carry.ready()) return carry;
		return walk;
	}
	bool mirrored(bool face_left) const { return face_left != art_faces_left; }
	glm::vec2 sprite_center(glm::vec2 pos, unsigned char pose, bool face_left) const {
		glm::vec2 placed = clip_for(pose).offset;
		if (mirrored(face_left)) placed.x = -placed.x;
		return pos + placed;
	}
};

// One row registers a character. See the roster in PlayMode::load_troop_sprite.
struct CharacterAnimDesc {
	char const *troop_name;
	Team team;
	char const *walk_prefix;
	int walk_frames;
	char const *attack_prefix;
	int attack_frames;
	bool art_faces_left;
	bool show_in_bar;
	bool fit_bar_icon;
	bool center_bar_icon;
	char const *carry_prefix = nullptr; // walk frames while carrying; same frame count as walk
};
