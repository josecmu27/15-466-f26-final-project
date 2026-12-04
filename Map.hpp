#pragma once

/*
 * Grid map for a 2D tower defense game.
 *
 * The board lies on the XY plane, z = 0, centered on the origin.
 * +X is right, +Y is up. Column index increases with +X. Row 0 is the
 * top row of the ASCII picture, so row index increases as Y decreases.
 * One cell is `tile_size()` world units. Draw sprites as flat quads in
 * this same plane; an orthographic camera looks down -Z.
 *
 */

#include "GL.hpp"

#include <glm/glm.hpp>

#include <string>
#include <vector>
#include <cstdint>

struct Map {
	struct Vertex {
		glm::vec3 Position;
		glm::u8vec4 Color;
	};

	Map();
	explicit Map(std::string const &ascii);
	~Map();

	void load(std::string const &ascii);

	static char const level_0[];
	static char const level_1[];
	static char const level_2[];

	glm::ivec2 friendly_cell;
	glm::ivec2 enemy_cell;

	Map(Map const &) = delete;
	Map &operator=(Map const &) = delete;

	glm::vec3 bounds_min() const;
	glm::vec3 bounds_max() const;

	int cols() const { return cols_; }
	int rows() const { return rows_; }

	// True when `world` (any z) lands inside the grid. Writes the cell.
	bool world_to_cell(glm::vec3 const &world, int &col, int &row) const;

	// Tells if grid space can be walked on
	bool is_walkable(int col, int row) const;

	// Friendly troops may be placed on walkable cells west of the river.
	bool can_place(int col, int row) const;

	bool near_base(int col, int row, bool is_enemy, float range) const;

	float place_range = 5.0f;
	float place_range_upgrade = 2.0f;

	void draw_bases(glm::mat4 const &clip) const;

	// `hover` outside the grid hides the cursor mark.
	void draw(glm::mat4 const &clip_from_world, float time, int hover_col, int hover_row, std::vector<glm::vec2> const &troop_positions) const;

	// Film grain, a hairline scratch, and a vignette. Vertices are in clip space;
	// pass glm::mat4(1.0f).
	void draw_film(glm::mat4 const &clip_from_clip, float time) const;

	glm::vec3 cell_center(int col, int row) const;

	// Axis-aligned footprint of each 2x2 base, in world space.
	glm::vec2 friendly_base_min() const { return friendly_base_min_; }
	glm::vec2 friendly_base_max() const { return friendly_base_max_; }
	glm::vec2 enemy_base_min() const { return enemy_base_min_; }
	glm::vec2 enemy_base_max() const { return enemy_base_max_; }

	// Center and half-size of a drawn tree. `enemy` selects the right-hand base.
	glm::vec2 base_center(bool enemy) const {
		if (enemy) {
			return 0.5f * (enemy_base_min() + enemy_base_max());
		}

		return 0.5f * (friendly_base_min() + friendly_base_max());
	};
	glm::vec2 base_half() const { return base_half_; }

private:
	enum class Tile : uint8_t {
		Grass,
		Base,
		Rock,
		Water,
		Bridge,
		BridgeV,
	};

	struct Stroke {
		std::vector< glm::vec2 > pts;
		float width = 0.08f;
		glm::u8vec4 color = glm::u8vec4(27, 16, 18, 255);
		float boil = 0.03f;
		int salt = 0;
		bool closed = false;
	};

	bool in_bounds(int col, int row) const;

	void build_from_ascii(std::string const &ascii);
	void rebuild();
	void upload(GLuint &vbo, GLuint &vao, std::vector< Vertex > const &verts) const;
	void draw_uploaded(GLuint vao, GLuint count, glm::mat4 const &clip_from_world) const;

	void release();

	size_t index(int col, int row) const;

	static constexpr float tile_size_ = 2.0f;

	int cols_ = 0;
	int rows_ = 0;
	std::vector< Tile > tiles_;

	std::vector< Vertex > backdrop_;
	std::vector< Stroke > strokes_;
	GLuint backdrop_vbo_ = 0;
	GLuint backdrop_vao_ = 0;
	GLuint backdrop_count_ = 0;

	mutable std::vector< Vertex > frame_;
	mutable GLuint frame_vbo_ = 0;
	mutable GLuint frame_vao_ = 0;

	void load_base_sprite();
	glm::vec2 base_anchor_ = glm::vec2(0.0f);
	glm::vec2 enemy_anchor_ = glm::vec2(0.0f);
	glm::vec2 friendly_base_min_ = glm::vec2(0.0f);
	glm::vec2 friendly_base_max_ = glm::vec2(0.0f);
	glm::vec2 enemy_base_min_ = glm::vec2(0.0f);
	glm::vec2 enemy_base_max_ = glm::vec2(0.0f);
	glm::vec2 base_half_ = glm::vec2(1.0f);
	glm::vec2 base_uv_min_ = glm::vec2(0.0f);
	glm::vec2 base_uv_max_ = glm::vec2(1.0f);
	GLuint base_tex_ = 0;
	GLuint base_vbo_ = 0;
	GLuint base_vao_ = 0;
};
