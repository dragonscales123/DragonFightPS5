/*
 * DragonFight - an original balloon-popping arcade game with baby dragons.
 *
 * Pip (the player) and the Thornback rivals are skinned glTF models rigged in
 * Blender (22 joints each). Every dragon is posed in code each frame: the bones
 * are turned about model-space axes, the joint matrices are computed on the CPU
 * and each instance gets its own slot in a dynamic uniform buffer, so any number
 * of rivals can be drawn with different poses from one model.
 *
 * Game space is the arcade's 960 x 540 playfield (pixels, y down); the world is
 * that playfield at 40 px a unit, y up, seen by a perspective camera.
 *
 * Controls: left stick or D-pad to steer, CROSS to flap (hold to keep flapping),
 * OPTIONS to pause, TRIANGLE in the pause screen to quit.
 *
 * Built on the PS5 Vulkan Template starter (MIT). Game code: the DragonFight project.
 */

#include "vulkanexamplebase.h"
#include "VulkanglTFModel.h"
#include "../../ps5/src/platform.h"
#include <random>
#include <unordered_map>
#include <functional>
#include <atomic>

// stb_image is compiled into the glTF loader (VulkanglTFModel.cpp); C linkage, so these name it from any namespace
extern "C" {
unsigned char *stbi_load(const char *filename, int *x, int *y, int *comp, int req_comp);
void stbi_image_free(void *retval_from_stbi_load);
}

// The foundation's one pad state (ps5/src/example_ps5.cpp), reached past this sample's namespace
struct pad &ps5_pad() __asm__("_Z7ps5_padv");

/* The game's own typefaces, baked at the sizes they are drawn at on a 4K screen. The overlay's
 * one 16 px font, stretched, was what made the text soft. fontBig is Lilita One, for headings. */
static ImFont *fontBig = nullptr, *fontMid = nullptr, *fontSmall = nullptr;
static void loadFonts(const std::string &dir)
{
	ImFontAtlas *atlas = ImGui::GetIO().Fonts;
	auto exists = [](const std::string &f) { FILE *h = fopen(f.c_str(), "rb"); if (h) fclose(h); return h != nullptr; };
	const std::string body = dir + "Roboto-Medium.ttf", big = dir + "fonts/LilitaOne-Regular.ttf";
	fontBig = fontMid = fontSmall = nullptr;
	if (!exists(body)) return;
	atlas->TexDesiredWidth = 4096;
	atlas->AddFontFromFileTTF(body.c_str(), 40.f);   // the first one is the overlay's default
	ImFontConfig c;
	c.OversampleH = c.OversampleV = 1;               // big enough already
	c.PixelSnapH = true;
	fontMid = atlas->AddFontFromFileTTF(body.c_str(), 104.f, &c);
	fontSmall = atlas->AddFontFromFileTTF(body.c_str(), 72.f, &c);
	if (exists(big)) fontBig = atlas->AddFontFromFileTTF(big.c_str(), 280.f, &c);
}

namespace df {

constexpr float DS = 1.3f;   // dragon size on screen
constexpr float W = 960.f, H = 540.f, WATER = 488.f, SC = 40.f;
inline float X(float x) { return (x - W / 2) / SC; }
inline float Y(float y) { return (H / 2 - y) / SC; }
inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float wdx(float d) { return d > W / 2 ? d - W : d < -W / 2 ? d + W : d; }
static std::mt19937 rng{ 1234 };
inline float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }

glm::vec3 lin(uint32_t hex)
{
	auto c = [](float v) { v /= 255.f; return v <= .04045f ? v / 12.92f : powf((v + .055f) / 1.055f, 2.4f); };
	return { c((hex >> 16) & 255), c((hex >> 8) & 255), c(hex & 255) };
}

struct Rect { float x, y, w, h; int ledge; };
/* A spinner: two balls on a bar, turning about a hub. Dragons and lightning bounce off it.
 * It can glide by (ax, ay) either side of its centre, once every per seconds. */
struct SpinDef { float x, y; int dir = 1; float ax = 0, ay = 0, per = 0; };
struct Layout { std::vector<Rect> plats; std::vector<glm::vec2> clouds; std::vector<SpinDef> spins; const char *note = ""; };
constexpr float SPIN_ARM = 34, SPIN_BALL = 14, SPIN_BAR = 5, SPIN_HUB = 10;   // px
const std::vector<Rect> LEDGES = { { -20, 430, 200, 80, -1 }, { 780, 430, 200, 80, 1 } };
/* The stages, in order. A spinner's sweep (SPIN_ARM + SPIN_BALL) keeps 30 px from every platform,
 * and is never over an island, so its top can always be walked (checkStages in the PC build). */
const std::vector<Layout> LAYOUTS = {
	{ { { 380, 300, 200, 22, 0 }, { 150, 185, 140, 22, 0 }, { 670, 185, 140, 22, 0 } }, { { 480, 92 } } },
	{ { { 110, 322, 120, 22, 0 }, { 420, 235, 120, 22, 0 }, { 730, 322, 120, 22, 0 }, { 250, 122, 100, 20, 0 }, { 610, 122, 100, 20, 0 } }, { { 150, 66 }, { 810, 66 } } },
	// 3: the first spinner
	{ { { 240, 270, 110, 22, 0 }, { 610, 270, 110, 22, 0 }, { 425, 160, 110, 22, 0 } }, { { 480, 62 }, { 96, 200 } },
		{ { 480, 300 } }, "Watch the spinner!" },
	{ { { 420, 330, 120, 22, 0 }, { 150, 200, 130, 22, 0 }, { 680, 200, 130, 22, 0 } }, { { 250, 80 }, { 710, 80 } },
		{ { 350, 265, -1 } } },
	{ { { 110, 322, 120, 22, 0 }, { 420, 235, 120, 22, 0 }, { 730, 322, 120, 22, 0 }, { 250, 122, 100, 20, 0 }, { 610, 122, 100, 20, 0 } }, { { 150, 66 }, { 810, 66 } },
		{ { 325, 265 }, { 635, 265, -1 } }, "Two spinners" },
	{ { { 200, 360, 110, 22, 0 }, { 650, 360, 110, 22, 0 }, { 425, 270, 110, 22, 0 }, { 60, 215, 110, 22, 0 }, { 790, 215, 110, 22, 0 } }, { { 250, 70 }, { 710, 70 } },
		{ { 368, 180 }, { 592, 180, -1 }, { 480, 385 } } },
	// 7: the first gliding spinner
	{ { { 130, 300, 120, 22, 0 }, { 710, 300, 120, 22, 0 }, { 400, 150, 160, 22, 0 } }, { { 200, 70 }, { 760, 70 } },
		{ { 480, 285, 1, 140, 0, 7 }, { 321, 140, -1 }, { 639, 140 } }, "Now they move!" },
	{ { { 110, 250, 90, 22, 0 }, { 435, 300, 90, 22, 0 }, { 760, 250, 90, 22, 0 }, { 435, 130, 90, 22, 0 } }, { { 200, 70 }, { 760, 70 } },
		{ { 300, 180 }, { 660, 180, -1 }, { 480, 405 }, { 300, 370, -1 }, { 660, 370 } }, "Spinner maze" },
	{ { { 60, 200, 110, 22, 0 }, { 790, 200, 110, 22, 0 }, { 210, 310, 85, 22, 0 }, { 665, 310, 85, 22, 0 }, { 430, 200, 100, 22, 0 } }, { { 180, 70 }, { 480, 70 }, { 780, 70 } },
		{ { 480, 370, 1, 0, 40, 5 }, { 365, 267, -1 }, { 595, 267 } } },
	{ { { 425, 250, 110, 22, 0 }, { 90, 290, 100, 22, 0 }, { 770, 290, 100, 22, 0 }, { 300, 170, 90, 22, 0 }, { 570, 170, 90, 22, 0 } }, { { 110, 80 }, { 480, 70 }, { 850, 80 } },
		{ { 480, 370, 1, 210, 0, 8 }, { 245, 110 }, { 715, 110, -1 } } },
	{ { { 185, 240, 110, 22, 0 }, { 665, 240, 110, 22, 0 }, { 425, 200, 110, 22, 0 } }, { { 150, 70 }, { 480, 62 }, { 810, 70 } },
		{ { 480, 352, 1, 0, 48, 5 }, { 350, 370, -1 }, { 610, 370 }, { 360, 150 }, { 600, 150, -1 } } },
	{ { { 440, 250, 80, 22, 0 }, { 130, 180, 80, 22, 0 }, { 750, 180, 80, 22, 0 }, { 235, 370, 80, 22, 0 }, { 645, 370, 80, 22, 0 } }, { { 250, 64 }, { 480, 60 }, { 710, 64 } },
		{ { 480, 395, 1, 0, 25, 4 }, { 377, 180, -1 }, { 583, 180 }, { 377, 320 }, { 583, 320, -1 } }, "The gauntlet" },
};
/* Past the last stage, the spinner stages (5 on) come round again, faster each time */
constexpr int LOOP_FROM = 4;
inline int stageOf(int wave) { const int n = (int)LAYOUTS.size(), w = std::max(0, wave - 1); return w < n ? w : LOOP_FROM + (w - n) % (n - LOOP_FROM); }
inline int loopOf(int wave) { const int n = (int)LAYOUTS.size(), w = std::max(0, wave - 1); return w < n ? 0 : 1 + (w - n) / (n - LOOP_FROM); }
struct Palette { uint32_t top, bot, fog, sun, m1, m2, w1, cl, rock, rock2, grass; float li, hi, sx, sy; };
const Palette PAL[4] = {
	{ 0x3fa8ff, 0xcdeeff, 0xbfe4fb, 0xfff3c4, 0x9fcbe6, 0x6fa9cf, 0x2a92d6, 0xffffff, 0xb08463, 0x8a6248, 0x5fd06e, 1.9f, .55f, -.55f, .55f },
	{ 0xff8e58, 0xffe2a6, 0xffd9a8, 0xffe3a8, 0xeaa684, 0xc47670, 0xd9805e, 0xfff1e0, 0xa46e52, 0x7d5040, 0x96d15a, 1.7f, .5f, .6f, .3f },
	{ 0x35266a, 0xf37d8c, 0xd77a92, 0xffc89c, 0x8a5a92, 0x5a3c78, 0x6c4b93, 0xf6c4d6, 0x8a6680, 0x5c4260, 0x5fb17d, 1.25f, .45f, 0.f, .05f },
	{ 0x070b26, 0x2a3c7c, 0x22306a, 0xdfe8ff, 0x2f3b70, 0x1e2752, 0x22397c, 0x8fa2d8, 0x5f5a86, 0x3f3b5e, 0x3f917c, .9f, .4f, .6f, .6f },
};
struct Tier { float fi, mv, ac, ag; uint32_t col; int pts[2]; };
const Tier TIER[3] = {
	{ .46f, 95, 130, .5f, 0xef4f7d, { 500, 1000 } },
	{ .34f, 125, 170, .68f, 0x22b894, { 750, 1500 } },
	{ .26f, 155, 215, .85f, 0xf4b33a, { 1000, 2000 } },
};

enum St { FLY, PUMP, CHUTE, FALL, DEAD, GONE };
struct Ent {
	float x = 0, y = 0, vx = 0, vy = 0;
	bool player = false;
	int face = 1, bal = 1;
	St st = FLY;
	bool g = false;
	float t = 0, flapA = 0, sq = 1, inv = 0, cd = 0;
	int tier = 0;
	float timer = 0, pmax = 1, pump = 0, turbo = 0, dec = 0, tx = 0, ty = 0, rot = 0;
	bool spl = false, done = false;
	float yaw = .75f;
	int pid = 0;          // player 0 or 1 (players only)
	int tierFrom = 0;     // a rival's colour before it powered up (blends to tier while it pumps)
	// animation clips (Blender, work/anim_clips.py): current, previous (fading out), flap layer
	float topT = 0, dive = 0;   // rivals: time spent at the top of the screen; time left of a dive away from it
	float bonk = 0;       // counts down after bouncing off a spinner (one sound a bounce)
	int clip = -1, pclip = -1;
	float ct = 0, pct = 0, fade = 1, flapT = 9, lastFlapA = 0;
};
struct Particle { glm::vec3 p, v; float l, m, s, r, vr, g; glm::vec3 c; int kind; };
struct Spark { float x, y, vx, vy, l, t; };
struct Spinner { SpinDef d; glm::vec2 p{ 0 }, v{ 0 }; float a = 0, w = 0, base = 0, t = 0, hit = 0; };
/* An arrow across the top of the screen: warn counts down first, at the edge it will come from */
struct Arrow { float x, y, vx, warn; bool dead = false; };
struct Bubble { float x, y, t; bool dead = false; };
struct Text { float x, y, t; std::string s; uint32_t col; };

} // namespace df
using namespace df;


/* DragonFight's own sound: short synthesized tones and noise, made live on the
 * audio thread. The game queues events (lock-free, one writer and one reader). */
struct Synth {
	enum Kind { TONE, NOISE };
	struct Ev { int kind, wave; float f0, f1, dur, vol, cut, delay; };
	struct Voice { Ev e; float t = 0, ph = 0, lp = 0; bool on = false; };
	static constexpr int Q = 128;
	Ev queue[Q];
	std::atomic<int> head{ 0 }, tail{ 0 };
	Voice v[24];
	uint32_t seed = 22222;
	bool muted = false;
	void push(const Ev &e) { int h = head.load(std::memory_order_relaxed), n = (h + 1) % Q; if (n == tail.load(std::memory_order_acquire)) return; queue[h] = e; head.store(n, std::memory_order_release); }
	void tone(float f0, float f1, float dur, int wave, float vol, float delay = 0) { push({ TONE, wave, f0, f1, dur, vol, 0, delay }); }
	void noise(float dur, float vol, float cut, float delay = 0) { push({ NOISE, 0, 0, 0, dur, vol, cut, delay }); }
	float rnd() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) * (2.0f / 16777216.0f) - 1.0f; }
	static void fill(int16_t *out, int count, void *user) { ((Synth *)user)->render(out, count); }
	void render(int16_t *out, int count)
	{
		while (tail.load(std::memory_order_relaxed) != head.load(std::memory_order_acquire)) {
			int t = tail.load(std::memory_order_relaxed);
			for (auto &x : v) if (!x.on) { x.e = queue[t]; x.t = -x.e.delay; x.ph = 0; x.lp = 0; x.on = true; break; }
			tail.store((t + 1) % Q, std::memory_order_release);
		}
		const float dt = 1.0f / 48000.0f;
		for (int i = 0; i < count; i++) {
			float mix = 0;
			for (auto &x : v) {
				if (!x.on) continue;
				x.t += dt;
				if (x.t < 0) continue;
				if (x.t >= x.e.dur) { x.on = false; continue; }
				float u = x.t / x.e.dur, env = expf(-u * 5.0f) * std::min(1.0f, x.t * 400.0f), smp;
				if (x.e.kind == NOISE) {
					float a = std::min(1.0f, x.e.cut * 6.2832f * dt);
					x.lp += (rnd() - x.lp) * a; smp = x.lp * (1 - u);
				} else {
					float f = x.e.f0 * powf(x.e.f1 / x.e.f0, u);
					x.ph += f * dt; x.ph -= floorf(x.ph);
					smp = x.e.wave == 0 ? (x.ph < .5f ? 1.f : -1.f) * .6f : x.e.wave == 1 ? (1 - 4 * fabsf(x.ph - .5f)) : (2 * x.ph - 1) * .7f;
				}
				mix += smp * env * x.e.vol;
			}
			mix += renderMusic(dt);
			if (muted) mix = 0;
			mix = mix / (1 + fabsf(mix));
			int16_t q = (int16_t)(mix * 26000);
			out[i * 2] = q; out[i * 2 + 1] = q;
		}
	}
	// the game's sounds
	void flap() { tone(480, 816, .07f, 1, .35f); }
	void pop() { noise(.12f, .9f, 3500); tone(900, 315, .12f, 0, .25f); }
	void bump() { tone(180, 108, .08f, 1, .4f); }
	void kick() { tone(320, 640, .1f, 0, .25f); tone(640, 960, .12f, 0, .2f, .06f); }
	void bow() { tone(300, 90, .12f, 2, .3f); noise(.2f, .5f, 4500, .03f); }
	void warn() { tone(880, 880, .08f, 0, .2f); tone(880, 880, .08f, 0, .2f, .16f); }
	void boing() { tone(190, 520, .16f, 1, .45f); tone(760, 1140, .07f, 1, .15f); }
	void splash() { noise(.45f, .8f, 800); }
	void coin() { tone(988, 988, .07f, 0, .2f); tone(1319, 1319, .16f, 0, .2f, .07f); }
	void die() { tone(700, 140, .8f, 1, .5f); }
	void zap() { noise(.3f, .8f, 6000); tone(110, 275, .3f, 2, .4f); }
	void waveStart() { const float n[4] = { 523, 659, 784, 1047 }; for (int i = 0; i < 4; i++) tone(n[i], n[i], .16f, 0, .2f, i * .095f); }
	void over() { const float n[4] = { 523, 415, 349, 262 }; for (int i = 0; i < 4; i++) tone(n[i], n[i], .3f, 1, .45f, i * .2f); }
	void powerUp() { const float n[4] = { 392, 523, 659, 784 }; for (int i = 0; i < 4; i++) tone(n[i], n[i] * 1.01f, .12f, 1, .22f, i * .06f); }
	void menu() { tone(660, 660, .05f, 1, .18f); }
	void nope() { tone(220, 180, .12f, 0, .15f); }

	/* ---- music: a small sequencer on the audio thread ----
	 * D Dorian, as old tunes are: a recorder lead, a lute/harp pluck, a low drone like a
	 * bagpipe's, and a tabor (a small drum). Track 1 is the title's slow tune (3/4), track 2
	 * the game's jig (6/8). Notes are MIDI numbers, 0 holds the last note, -1 is a rest. */
	enum MKind { M_LEAD, M_PLUCK, M_TABOR };
	struct MV { int kind = 0; float f = 0, t = 0, dur = 0, vol = 0, ph = 0, ph2 = 0, lp = 0; bool on = false; };
	struct Tune { float step; int bars, barSteps; const int8_t *lead; const int8_t *roots; int style; };
	std::atomic<int> musicReq{ 0 };
	std::atomic<float> musicVol{ 1.f };
	int musicCur = 0, musicStep = 0;
	float musicGain = 0, musicT = 0, droneT = 0;
	MV mv[16];
	void music(int track) { musicReq.store(track, std::memory_order_relaxed); }
	void musicLevel(float v) { musicVol.store(v, std::memory_order_relaxed); }
	static float mtof(int n) { return 440.f * powf(2.f, (n - 69) / 12.f); }
	static const Tune &tune(int t)
	{
		static const int8_t titleLead[48] = {
			69, 0, 74, 0, 72, 0,   69, 0, 0, 67, 65, 67,   69, 0, 65, 0, 62, 0,   64, 0, 0, 0, 0, -1,
			65, 0, 69, 0, 72, 0,   74, 0, 0, 72, 69, 72,   69, 0, 67, 0, 64, 0,   62, 0, 0, 0, 0, -1 };
		static const int8_t titleRoots[8] = { 50, 45, 50, 45, 41, 48, 43, 50 };
		static const int8_t gameLead[96] = {
			74, 0, 69, 74, 76, 77,   76, 74, 72, 69, 0, 0,   72, 0, 67, 72, 74, 76,   74, 72, 69, 67, 0, 0,
			77, 0, 76, 74, 0, 72,    69, 0, 72, 74, 0, 76,   77, 76, 74, 72, 69, 72,  74, 0, 0, 62, 0, -1,
			69, 0, 74, 0, 77, 0,     76, 0, 72, 0, 69, 0,    67, 0, 72, 0, 76, 0,     74, 0, 0, 0, 0, -1,
			77, 76, 77, 79, 77, 76,  74, 72, 74, 76, 74, 72, 69, 72, 76, 74, 72, 71,  74, 0, 0, 0, 0, -1 };
		static const int8_t gameRoots[16] = { 50, 45, 48, 43, 41, 45, 50, 50, 50, 45, 48, 50, 41, 43, 45, 50 };
		static const Tune T[2] = { { 60.f / 84 / 2, 8, 6, titleLead, titleRoots, 0 }, { 60.f / 100 / 3, 16, 6, gameLead, gameRoots, 1 } };
		return T[t == 2 ? 1 : 0];
	}
	void mnote(int kind, float f, float dur, float vol)
	{
		for (auto &m : mv) if (!m.on) { m = MV{ kind, f, 0, dur, vol, 0, 0, 0, true }; return; }
	}
	void musicStepOn(const Tune &tu, int st)
	{
		const int n = tu.lead[st];
		if (n > 0) {
			int hold = 1;
			while (hold < 8 && tu.lead[(st + hold) % (tu.bars * tu.barSteps)] == 0) hold++;
			mnote(M_LEAD, mtof(n), hold * tu.step * .95f, .55f);
		}
		const int b = st % tu.barSteps, root = tu.roots[st / tu.barSteps];
		if (tu.style == 0) {   // title: a slow harp arpeggio
			if (b == 0) { mnote(M_PLUCK, mtof(root), 1.6f, .7f); mnote(M_TABOR, 0, .35f, .35f); }
			if (b == 2) mnote(M_PLUCK, mtof(root + 7), 1.2f, .4f);
			if (b == 4) mnote(M_PLUCK, mtof(root + 12), 1.0f, .35f);
		} else {               // game: a jig, lute on the dotted beats and the tabor driving it
			if (b == 0) mnote(M_PLUCK, mtof(root), .55f, .75f);
			if (b == 3) mnote(M_PLUCK, mtof(root + 7), .45f, .55f);
			if (b == 0) mnote(M_TABOR, 0, .3f, .8f);
			if (b == 3) mnote(M_TABOR, 0, .22f, .5f);
			if (b == 5) mnote(M_TABOR, 0, .15f, .3f);
		}
	}
	float renderMusic(float dt)
	{
		const int req = musicReq.load(std::memory_order_relaxed);
		if (req != musicCur) {
			musicGain -= dt / .35f;
			if (musicGain <= 0) {
				musicGain = 0; musicCur = req; musicStep = 0;
				for (auto &m : mv) m.on = false;
				musicT = musicCur ? tune(musicCur).step : 0;   // play the first step at once
			}
		} else if (musicCur) musicGain = std::min(1.f, musicGain + dt / .6f);
		if (!musicCur && musicGain <= 0) return 0;
		float out = 0;
		if (musicCur) {
			const Tune &tu = tune(musicCur);
			musicT += dt;
			while (musicT >= tu.step) { musicT -= tu.step; musicStepOn(tu, musicStep); musicStep = (musicStep + 1) % (tu.bars * tu.barSteps); }
			// the drone: D and A, soft and steady
			droneT += dt;
			const float d1 = fmodf(droneT * 73.42f, 1.f), d2 = fmodf(droneT * 110.0f, 1.f);
			out += ((1 - 4 * fabsf(d1 - .5f)) * .09f + (1 - 4 * fabsf(d2 - .5f)) * .05f) * (tu.style ? 1.f : .8f);
		}
		for (auto &m : mv) {
			if (!m.on) continue;
			m.t += dt;
			if (m.t >= m.dur) { m.on = false; continue; }
			float v = 0;
			if (m.kind == M_LEAD) {          // recorder: a near-sine with gentle vibrato and breath
				const float vib = 1 + .006f * sinf(m.t * 34.5f) * std::min(1.f, m.t * 4);
				m.ph += m.f * vib * dt; m.ph -= floorf(m.ph);
				const float a = 6.2831853f * m.ph;
				const float env = std::min(1.f, m.t / .03f) * std::min(1.f, (m.dur - m.t) / .07f);
				v = (sinf(a) + .16f * sinf(2 * a) + .05f * sinf(3 * a) + .03f * rnd()) * env;
			} else if (m.kind == M_PLUCK) {  // lute/harp: triangle plus a little saw, darkening as it rings
				m.ph += m.f * dt; m.ph -= floorf(m.ph);
				m.ph2 += m.f * 1.003f * dt; m.ph2 -= floorf(m.ph2);
				const float x = (1 - 4 * fabsf(m.ph - .5f)) * .7f + (2 * m.ph2 - 1) * .3f;
				const float k = .3f * expf(-m.t * 3) + .04f;
				m.lp += (x - m.lp) * k;
				v = m.lp * expf(-m.t * 3.2f) * std::min(1.f, m.t * 300);
			} else {                         // tabor: a soft thud and a skin of noise
				m.ph += (70 + 40 * expf(-m.t * 30)) * dt; m.ph -= floorf(m.ph);
				m.lp += (rnd() - m.lp) * .12f;
				v = sinf(6.2831853f * m.ph) * expf(-m.t * 14) * .9f + m.lp * expf(-m.t * 28) * .9f;
			}
			out += v * m.vol;
		}
		return out * .2f * musicGain * musicVol.load(std::memory_order_relaxed);
	}
};

/* A rigged dragon model, posed per instance in code */
/* Keyed clips baked by work/anim_clips.py: per frame, each bone's rotation as a
 * model-space delta on top of its rest pose (glTF axes), plus a hips offset. */
struct Clip {
	std::string name;
	float fps = 30, dur = 0;
	int frames = 0;
	bool loop = true;
	std::vector<glm::quat> q;   // frames * bones
	std::vector<glm::vec3> hip; // frames
};
enum ClipId { C_IDLE, C_WALK, C_FLY, C_FLAP, C_CHUTE, C_PUMP, C_TUMBLE, C_CHEER, C_COUNT };
static const char *CLIP_NAMES[C_COUNT] = { "idle", "walk", "fly", "flap", "chute", "pump", "tumble", "cheer" };
constexpr int MAX_BONES = 32;
struct AnimPose { glm::quat q[MAX_BONES]; glm::vec3 hip; };

struct Dragon {
	vkglTF::Model model;
	vkglTF::Skin *skin = nullptr;
	std::unordered_map<std::string, vkglTF::Node *> bone;
	std::unordered_map<vkglTF::Node *, glm::quat> rest, restModel;
	std::unordered_map<vkglTF::Node *, glm::mat4> global;
	std::unordered_map<vkglTF::Node *, glm::vec3> restT;
	std::vector<vkglTF::Node *> animBones; // in the clip file's bone order
	int clipIndex[C_COUNT];
	std::vector<Clip> clips;
	glm::mat3 hipParentInv{ 1.0f };

	bool loadAnim(const std::string &path)
	{
		for (int &c : clipIndex) c = -1;
		FILE *f = fopen(path.c_str(), "rb");
		if (!f) return false;
		std::vector<uint8_t> b;
		uint8_t buf[4096];
		size_t n;
		while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
		fclose(f);
		size_t o = 0;
		auto need = [&](size_t k) { return o + k <= b.size(); };
		auto u32 = [&]() { uint32_t v; memcpy(&v, &b[o], 4); o += 4; return v; };
		auto f32 = [&]() { float v; memcpy(&v, &b[o], 4); o += 4; return v; };
		auto str = [&]() { uint8_t l = b[o++]; std::string s((const char *)&b[o], l); o += l; return s; };
		if (!need(12) || memcmp(b.data(), "DFA1", 4) != 0) return false;
		o = 4;
		const uint32_t nb = u32(), nc = u32();
		if (nb > MAX_BONES) return false;
		for (uint32_t i = 0; i < nb; i++) {
			if (!need(1)) return false;
			std::string nm = str();
			auto it = bone.find(nm);
			animBones.push_back(it == bone.end() ? nullptr : it->second);
		}
		for (uint32_t c = 0; c < nc; c++) {
			Clip cl;
			if (!need(1)) return false;
			cl.name = str();
			if (!need(12)) return false;
			cl.fps = f32(); cl.frames = (int)u32(); cl.loop = u32() != 0;
			cl.dur = cl.loop ? cl.frames / cl.fps : (cl.frames - 1) / cl.fps;
			if (!need((size_t)cl.frames * (nb * 16 + 12))) return false;
			for (int fr = 0; fr < cl.frames; fr++) {
				for (uint32_t i = 0; i < nb; i++) {
					float x = f32(), y = f32(), z = f32(), w = f32();
					cl.q.push_back(glm::normalize(glm::quat(w, x, y, z)));
				}
				float x = f32(), y = f32(), z = f32();
				cl.hip.push_back({ x, y, z });
			}
			for (int k = 0; k < C_COUNT; k++) if (cl.name == CLIP_NAMES[k]) clipIndex[k] = (int)clips.size();
			clips.push_back(std::move(cl));
		}
		// hips offsets are in model space; the hips node's translation is in its parent's space
		auto h = bone.find("hips");
		if (h != bone.end() && h->second->parent) hipParentInv = glm::inverse(glm::mat3(global[h->second->parent]));
		return true;
	}
	bool hasClip(int id) const { return clipIndex[id] >= 0; }
	/* Sample clip id at time t (seconds) into out */
	void sample(int id, float t, AnimPose &out) const
	{
		const Clip &c = clips[clipIndex[id]];
		const size_t nb = animBones.size();
		float fpos = t * c.fps;
		int f0, f1;
		float u;
		if (c.loop) {
			fpos = fmodf(fpos, (float)c.frames);
			if (fpos < 0) fpos += c.frames;
			f0 = (int)fpos; u = fpos - f0; f0 %= c.frames; f1 = (f0 + 1) % c.frames;
		} else {
			fpos = std::min(std::max(fpos, 0.f), (float)(c.frames - 1));
			f0 = (int)fpos; u = fpos - f0; f1 = std::min(f0 + 1, c.frames - 1);
		}
		for (size_t i = 0; i < nb; i++) out.q[i] = glm::slerp(c.q[f0 * nb + i], c.q[f1 * nb + i], u);
		out.hip = glm::mix(c.hip[f0], c.hip[f1], u);
	}
	static void blend(AnimPose &a, const AnimPose &b, float w, size_t nb)
	{
		for (size_t i = 0; i < nb; i++) a.q[i] = glm::slerp(a.q[i], b.q[i], w);
		a.hip = glm::mix(a.hip, b.hip, w);
	}
	/* Pose the skeleton from a sampled pose (resets every animated bone) */
	void apply(const AnimPose &p)
	{
		for (size_t i = 0; i < animBones.size(); i++) {
			vkglTF::Node *n = animBones[i];
			if (!n) continue;
			const glm::quat &R = restModel[n];
			n->rotation = rest[n] * (glm::inverse(R) * p.q[i] * R);
		}
		auto h = bone.find("hips");
		if (h != bone.end()) h->second->translation = restT[h->second] + hipParentInv * p.hip;
	}

	void computeGlobals()
	{
		std::function<void(vkglTF::Node *, const glm::mat4 &)> walk = [&](vkglTF::Node *n, const glm::mat4 &parent) {
			glm::mat4 m = parent * n->localMatrix();
			global[n] = m;
			for (auto *c : n->children) walk(c, m);
		};
		for (auto *n : model.nodes) walk(n, glm::mat4(1.0f));
	}
	void prepare()
	{
		skin = model.skins.empty() ? nullptr : model.skins[0];
		for (auto *n : model.linearNodes) {
			bone[n->name] = n;
			rest[n] = n->rotation;
			restT[n] = n->translation;
		}
		computeGlobals();
		for (auto &[n, m] : global) {
			glm::mat3 r(m);
			r[0] = glm::normalize(r[0]); r[1] = glm::normalize(r[1]); r[2] = glm::normalize(r[2]);
			restModel[n] = glm::quat_cast(r);
		}
	}
	void resetPose() { for (auto &[n, q] : rest) n->rotation = q; for (auto &[n, t] : restT) n->translation = t; }
	/* Turn a bone about a model-space axis, on top of its rest pose */
	void rot(const char *name, glm::vec3 axis, float ang)
	{
		auto it = bone.find(name);
		if (it == bone.end()) return;
		vkglTF::Node *n = it->second;
		glm::vec3 a = glm::inverse(restModel[n]) * axis;
		n->rotation = n->rotation * glm::angleAxis(ang, glm::normalize(a));
	}
	void joints(glm::mat4 *out)
	{
		computeGlobals();
		for (size_t i = 0; i < skin->joints.size() && i < 24; i++) {
			out[i] = global[skin->joints[i]] * skin->inverseBindMatrices[i];
		}
	}
	glm::vec3 boneTip(const char *name, float len)
	{
		auto it = bone.find(name);
		if (it == bone.end()) return glm::vec3(0);
		return glm::vec3(global[it->second] * glm::vec4(0, len, 0, 1));
	}
};

struct PV { glm::vec3 p, n; };
struct Shape { uint32_t first = 0, count = 0; };

class VulkanExample : public VulkanExampleBase
{
public:
	/* ---------------- rendering state ---------------- */
	Dragon pip, thorn;
	Synth sfx;
	bool audioOn = false;
	std::vector<PV> pv;
	std::vector<uint32_t> pi;
	vks::Buffer vbuf, ibuf;
	Shape sSphere, sBox, sCone, sCyl, sGrid, sDome, sCone4, sTorus;

	struct SceneUBO {
		glm::mat4 proj, view;
		glm::vec4 lightDir, camPos, skyTop, skyBot, ground, sunCol, fogCol, misc, sunScreen;
	} sceneData;
	struct InstUBO { glm::mat4 model; glm::mat4 joints[24]; glm::vec4 tint; };
	static constexpr uint32_t MAX_INST = 64;
	VkDeviceSize instStride = 0;
	std::array<vks::Buffer, maxConcurrentFrames> sceneBuf, instBuf;
	std::array<VkDescriptorSet, maxConcurrentFrames> sceneSet{}, instSet{};
	VkDescriptorSetLayout sceneLayout = VK_NULL_HANDLE, instLayout = VK_NULL_HANDLE;
	VkPipelineLayout primLayout = VK_NULL_HANDLE, skinLayout = VK_NULL_HANDLE;
	// painted backdrop (Background/backdrop_panorama.png)
	vks::Texture2D backTex;
	bool hasBackdrop = false;
	VkDescriptorSetLayout texLayout = VK_NULL_HANDLE;
	VkDescriptorSet backSet = VK_NULL_HANDLE;
	VkPipelineLayout backLayout = VK_NULL_HANDLE;
	VkPipeline pBack = VK_NULL_HANDLE;
	// medieval scenery from image-to-3D (Background/*.glb, cut down in Blender)
	vkglTF::Model envTower, envPlat, envCastle;
	vkglTF::Model actShark, actCloud, actSpinner;   // the hazards: made in Meshy, cut down by tools/blender/prep_models.py
	bool hasAct = false;
	/* The floating islands: 0 is the first meadow (envPlat), 1-7 the later ones. Sizes are
	 * their footprints after Blender (work/env_export): walk line at y 0, centred. zoff moves
	 * the walking lane off-centre (model units, + is toward the front) to clear props. */
	struct IsleInfo { const char *dir; float W, D, zoff; bool flip; };
	static constexpr int ISLES = 8;
	static constexpr IsleInfo ISLE[ISLES] = {
		{ "platform", 1.894f, 1.680f, 0.f, true },
		{ "isle_autumn", 1.742f, 1.572f, 0.f, false },
		{ "isle_dungeon", 1.882f, 1.892f, 0.f, false },
		{ "isle_meadow2", 1.902f, 1.398f, 0.f, true },
		{ "isle_mushroom", 1.602f, 1.880f, 0.f, false },
		{ "isle_ruins", 1.902f, 1.630f, 0.f, true },
		{ "isle_hay", 1.900f, 1.435f, .36f, false },     // the bales sit mid-back: walk in front of them
		{ "isle_snow", 1.902f, 1.904f, 0.f, false },
	};
	/* Which islands each time of day uses (pal: day, golden, dusk, night) */
	static constexpr int ISLE_SET[4][4] = { { 0, 3, 5, 2 }, { 1, 6, 0, 5 }, { 4, 5, 2, 1 }, { 7, 4, 2, 3 } };
	std::array<vkglTF::Model, ISLES - 1> isleM;
	std::array<bool, ISLES> isleOk{};
	vkglTF::Model &isleModel(int i) { return i == 0 ? envPlat : isleM[i - 1]; }
	bool hasEnv = false;
	VkPipeline pMesh = VK_NULL_HANDLE;

	/* ---- ray-traced reflections on the sea (ray queries) ---- */
	bool rtSupported = false, rtOn = true;
	float rtMsgT = 0, fpsAvg = 60;
	VkPhysicalDeviceVulkan12Features vk12{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	VkPhysicalDeviceAccelerationStructureFeaturesKHR asFeat{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
	VkPhysicalDeviceRayQueryFeaturesKHR rqFeat{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
	struct AccelS { VkAccelerationStructureKHR h = VK_NULL_HANDLE; vks::Buffer buf; uint64_t addr = 0; };
	/* One entry per TLAS instance, read by water.frag (same layout as RtInst there) */
	struct RtInstGPU { uint32_t idx[2], pn[2], uv[2], pnStride, nrmOff, uvStride; int32_t tex, tier; uint32_t pad; float color[4]; };
	static_assert(sizeof(RtInstGPU) == 64, "RtInst layout");
	static constexpr int MAX_RT_DRAGONS = 12, MAX_TLAS = 64;
	AccelS blasTower, blasPlat, blasCastle, blasBalloon, tlas;
	std::array<AccelS, ISLES - 1> blasIsle;
	struct DragonSlot { vks::Buffer verts; AccelS blas; };
	std::array<DragonSlot, MAX_RT_DRAGONS> rtSlots;
	VkDeviceSize slotScratch = 0;
	vks::Buffer rtScratch, tlasInst[maxConcurrentFrames], rtTable[maxConcurrentFrames];
	VkPipeline pSkinCS = VK_NULL_HANDLE, pWater = VK_NULL_HANDLE;
	VkPipelineLayout skinCSLayout = VK_NULL_HANDLE, waterLayout = VK_NULL_HANDLE;
	VkDescriptorSetLayout waterSetLayout = VK_NULL_HANDLE;
	VkDescriptorSet waterSet[maxConcurrentFrames]{};
	struct RtDragon { Dragon *d; uint32_t slot; glm::mat4 world; int tier; };
	struct RtStatic { int kind; glm::mat4 M; int isle = 0; };   // 0 tower, 1 island (which: isle), 2 castle
	struct RtBall { glm::mat4 M; glm::vec4 col; };
	std::vector<RtDragon> rtDragons;
	std::vector<RtStatic> rtStatics;
	std::vector<RtBall> rtBalls;
	VkPipeline pSky = VK_NULL_HANDLE, pPrim = VK_NULL_HANDLE, pBlend = VK_NULL_HANDLE, pSkin = VK_NULL_HANDLE;
	struct PC { glm::mat4 model; glm::vec4 color, params; };
	VkCommandBuffer cb = VK_NULL_HANDLE;
	uint32_t instCount = 0;

	/* ---------------- game state ---------------- */
	enum Mode { TITLE, PLAY, CLEAR, OVER } mode = TITLE;
	bool paused = false;
	int score = 0, best = 0, wave = 0, lives = 2;
	float gt = 0, shake = 0, sparkT = 20, respawn = 0, clearT = 0, overT = 0, bannerT = -1;
	std::string banner1, banner2;
	int pal = 0;
	std::vector<Rect> PL;
	struct Cloud { glm::vec2 p; float warn; };
	std::vector<Cloud> clouds;
	std::vector<Spinner> spins;
	std::vector<Arrow> arrows;
	float campT = 0, arrowCd = 0;   // how long a player has stayed at the top; rest between volleys
	int arrowHits = 0, arrowShots = 0;
	int bounces = 0;
	std::vector<Ent> E;
	/* Up to two players: Pl[0] is the first controller's Pip, Pl[1] the second's (blue) */
	Ent Pl[2];
	bool hasP[2] = { false, false };
	int scoreP[2] = { 0, 0 }, livesP[2] = { 2, -1 };
	float respawnP[2] = { 0, 0 }, rumbleP[2] = { 0, 0 };
	int nPl = 1;
	enum GameType { SOLO, COOP, VERSUS } gameType = SOLO;
	int menuSel = 0;
	bool p2Connected = false;
	float menuMsgT = 0, stickPrevY = 0;
	std::vector<Particle> parts;
	std::vector<Spark> sparks;
	std::vector<Bubble> bubbles;
	std::vector<Text> texts;
	struct { bool on = false; float x = 0, y = H, t = 0, watch = 0; Ent *grab = nullptr; } fish;
	bool flapEdge[2] = { false, false }, flapHeld[2] = { false, false };
	float steer[2] = { 0, 0 };
	float camX = 0, camY = 0, acc = 0, rumbleT = 0;
	std::vector<glm::vec4> bgClouds;

	VulkanExample() : VulkanExampleBase()
	{
		title = "DragonFight";
		apiVersion = VK_API_VERSION_1_3;
		useDynamicRendering = true;
		requiresStencil = true;
		deviceCreatepNextChain = &baseDynamicRenderingFeatures;
#if defined(VK_EXAMPLE_PS5)
		ps5.ownOverlay = true;
#endif
		ui.visible = true;
		loadFonts(getAssetPath());   // before the overlay bakes its font texture
		for (int i = 0; i < 8; i++) bgClouds.push_back({ rnd(-34, 34), rnd(-.5f, 8), -9 - rnd(0, 22), rnd(.9f, 1.8f) });
	}

	~VulkanExample()
	{
		if (audioOn) audio_stop();
		if (device) {
			vkDeviceWaitIdle(device);
			destroyRayTracing();
			for (auto p : { pSky, pPrim, pBlend, pSkin, pBack, pMesh }) if (p) vkDestroyPipeline(device, p, nullptr);
			if (backLayout) vkDestroyPipelineLayout(device, backLayout, nullptr);
			if (texLayout) vkDestroyDescriptorSetLayout(device, texLayout, nullptr);
			if (hasBackdrop) backTex.destroy();
			vkDestroyPipelineLayout(device, primLayout, nullptr);
			vkDestroyPipelineLayout(device, skinLayout, nullptr);
			vkDestroyDescriptorSetLayout(device, sceneLayout, nullptr);
			vkDestroyDescriptorSetLayout(device, instLayout, nullptr);
			for (auto &b : sceneBuf) b.destroy();
			for (auto &b : instBuf) b.destroy();
			vbuf.destroy();
			ibuf.destroy();
		}
	}

	void getEnabledFeatures() override
	{
		if (deviceFeatures.samplerAnisotropy) enabledFeatures.samplerAnisotropy = VK_TRUE;
		// ray queries for the sea's reflections, if this GPU and driver have them
		uint32_t n = 0;
		vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &n, nullptr);
		std::vector<VkExtensionProperties> ext(n);
		vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &n, ext.data());
		auto has = [&](const char *e) { for (auto &x : ext) if (!strcmp(x.extensionName, e)) return true; return false; };
		VkPhysicalDeviceVulkan12Features v{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		VkPhysicalDeviceAccelerationStructureFeaturesKHR a{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, .pNext = &v };
		VkPhysicalDeviceRayQueryFeaturesKHR q{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, .pNext = &a };
		VkPhysicalDeviceFeatures2 f2{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &q };
		vkGetPhysicalDeviceFeatures2(physicalDevice, &f2);
		rtSupported = has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && has(VK_KHR_RAY_QUERY_EXTENSION_NAME) && has(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)
			&& q.rayQuery && a.accelerationStructure && v.bufferDeviceAddress && v.shaderSampledImageArrayNonUniformIndexing;
		if (rtSupported) {
			vk12.bufferDeviceAddress = VK_TRUE;
			vk12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
			asFeat.accelerationStructure = VK_TRUE;
			rqFeat.rayQuery = VK_TRUE;
			rqFeat.pNext = &asFeat;
			asFeat.pNext = &vk12;
			vk12.pNext = &baseDynamicRenderingFeatures;
			deviceCreatepNextChain = &rqFeat;
		}
		say("[DragonFight] PS5 version: %s", PS5_CONTENT_VERSION);
		say("[DragonFight] ray queries: %s", rtSupported ? "yes" : "no (plain sea)");
	}
	void getEnabledExtensions() override
	{
		if (!rtSupported) return;
		enabledDeviceExtensions.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
		enabledDeviceExtensions.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
		enabledDeviceExtensions.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
	}

	/* ---------------- geometry ---------------- */
	Shape begin() { Shape s; s.first = (uint32_t)pi.size(); return s; }
	void end(Shape &s) { s.count = (uint32_t)pi.size() - s.first; }
	void tri(glm::vec3 a, glm::vec3 b, glm::vec3 c, bool flat, glm::vec3 na = {}, glm::vec3 nb = {}, glm::vec3 nc = {})
	{
		if (flat) { glm::vec3 n = glm::normalize(glm::cross(b - a, c - a)); na = nb = nc = n; }
		uint32_t i = (uint32_t)pv.size();
		pv.push_back({ a, na }); pv.push_back({ b, nb }); pv.push_back({ c, nc });
		pi.push_back(i); pi.push_back(i + 1); pi.push_back(i + 2);
	}
	Shape makeSphere(int seg, int ring, float maxTheta = glm::pi<float>())
	{
		Shape s = begin();
		uint32_t base = (uint32_t)pv.size();
		for (int r = 0; r <= ring; r++) {
			float th = maxTheta * r / ring;
			for (int k = 0; k <= seg; k++) {
				float ph = glm::two_pi<float>() * k / seg;
				glm::vec3 n(sinf(th) * cosf(ph), cosf(th), sinf(th) * sinf(ph));
				pv.push_back({ n, n });
			}
		}
		for (int r = 0; r < ring; r++)
			for (int k = 0; k < seg; k++) {
				uint32_t a = base + r * (seg + 1) + k, b = a + seg + 1;
				pi.insert(pi.end(), { a, b, a + 1, a + 1, b, b + 1 });
			}
		end(s);
		return s;
	}
	Shape makeBox()
	{
		Shape s = begin();
		glm::vec3 c[8];
		for (int i = 0; i < 8; i++) c[i] = { (i & 1) ? .5f : -.5f, (i & 2) ? .5f : -.5f, (i & 4) ? .5f : -.5f };
		int f[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
		for (auto &q : f) { tri(c[q[0]], c[q[1]], c[q[2]], true); tri(c[q[0]], c[q[2]], c[q[3]], true); }
		end(s);
		return s;
	}
	Shape makeCone(int seg)   // radius 1 at y=-.5, apex at y=.5, faceted
	{
		Shape s = begin();
		for (int k = 0; k < seg; k++) {
			float a0 = glm::two_pi<float>() * k / seg, a1 = glm::two_pi<float>() * (k + 1) / seg;
			glm::vec3 p0(cosf(a0), -.5f, sinf(a0)), p1(cosf(a1), -.5f, sinf(a1));
			tri(glm::vec3(0, .5f, 0), p1, p0, true);
			tri(glm::vec3(0, -.5f, 0), p0, p1, true);
		}
		end(s);
		return s;
	}
	Shape makeCyl(int seg)
	{
		Shape s = begin();
		for (int k = 0; k < seg; k++) {
			float a0 = glm::two_pi<float>() * k / seg, a1 = glm::two_pi<float>() * (k + 1) / seg;
			glm::vec3 n0(cosf(a0), 0, sinf(a0)), n1(cosf(a1), 0, sinf(a1));
			glm::vec3 b0 = n0 + glm::vec3(0, -.5f, 0), b1 = n1 + glm::vec3(0, -.5f, 0), t0 = n0 + glm::vec3(0, .5f, 0), t1 = n1 + glm::vec3(0, .5f, 0);
			tri(b0, t1, b1, false, n0, n1, n1);
			tri(b0, t0, t1, false, n0, n0, n1);
		}
		end(s);
		return s;
	}
	Shape makeTorus(int seg, int side, float r)   // ring of radius 1 in the xy plane, tube radius r
	{
		Shape s = begin();
		const uint32_t base = (uint32_t)pv.size();
		for (int k = 0; k <= seg; k++)
			for (int j = 0; j <= side; j++) {
				const float a = glm::two_pi<float>() * k / seg, b = glm::two_pi<float>() * j / side;
				const glm::vec3 c(cosf(a), sinf(a), 0), n(c * cosf(b) + glm::vec3(0, 0, sinf(b)));
				pv.push_back({ c + n * r, n });
			}
		for (int k = 0; k < seg; k++)
			for (int j = 0; j < side; j++) {
				const uint32_t a = base + k * (side + 1) + j, b = a + side + 1;
				pi.insert(pi.end(), { a, b, a + 1, a + 1, b, b + 1 });
			}
		end(s);
		return s;
	}
	Shape makeGrid(int n, float size)
	{
		Shape s = begin();
		uint32_t base = (uint32_t)pv.size();
		for (int z = 0; z <= n; z++)
			for (int x = 0; x <= n; x++)
				pv.push_back({ glm::vec3((x / (float)n - .5f) * size, 0, (z / (float)n - .5f) * size), glm::vec3(0, 1, 0) });
		for (int z = 0; z < n; z++)
			for (int x = 0; x < n; x++) {
				uint32_t a = base + z * (n + 1) + x, b = a + n + 1;
				pi.insert(pi.end(), { a, b, a + 1, a + 1, b, b + 1 });
			}
		end(s);
		return s;
	}
	void buildGeometry()
	{
		sSphere = makeSphere(28, 18);
		sDome = makeSphere(16, 8, glm::half_pi<float>());
		sBox = makeBox();
		sCone = makeCone(7);
		sCone4 = makeCone(5);
		sCyl = makeCyl(10);
		sTorus = makeTorus(28, 12, .3f);
		sGrid = makeGrid(160, 1.0f);
		const VkBufferUsageFlags rtUse = rtSupported ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : 0;
		VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | rtUse, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &vbuf, pv.size() * sizeof(PV), pv.data()));
		VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_INDEX_BUFFER_BIT | rtUse, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &ibuf, pi.size() * sizeof(uint32_t), pi.data()));
	}

	/* ---------------- setup ---------------- */
	void loadAssets()
	{
		// the reflections read model vertices and indices by address and build acceleration structures from them
		if (rtSupported) vkglTF::memoryPropertyFlags = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		pip.model.loadFromFile(getAssetPath() + "models/dragonfight/pip/pip.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
		thorn.model.loadFromFile(getAssetPath() + "models/dragonfight/thornback/thornback.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
		pip.prepare();
		thorn.prepare();
		const bool pa = pip.loadAnim(getAssetPath() + "models/dragonfight/pip/pip.dfanim");
		const bool ta = thorn.loadAnim(getAssetPath() + "models/dragonfight/thornback/thornback.dfanim");
		{
			const std::string bp = getAssetPath() + "models/dragonfight/backdrop/backdrop.jpg";
			int w = 0, h = 0, n = 0;
			if (unsigned char *px = stbi_load(bp.c_str(), &w, &h, &n, 4)) {
				backTex.fromBuffer(px, (VkDeviceSize)w * h * 4, VK_FORMAT_R8G8B8A8_UNORM, w, h, vulkanDevice, queue);
				stbi_image_free(px);
				hasBackdrop = true;
			}
			say("[DragonFight] backdrop: %s (%dx%d)", hasBackdrop ? "ok" : "missing", w, h);
		}
		{
			auto exists = [](const std::string &f) { FILE *h = fopen(f.c_str(), "rb"); if (h) fclose(h); return h != nullptr; };
			const std::string e = getAssetPath() + "models/dragonfight/env/";
			if (exists(e + "tower/tower.gltf") && exists(e + "platform/platform.gltf") && exists(e + "castle/castle.gltf")) {
				envTower.loadFromFile(e + "tower/tower.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				envPlat.loadFromFile(e + "platform/platform.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				envCastle.loadFromFile(e + "castle/castle.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				hasEnv = true;
				isleOk[0] = true;
				int extra = 0;
				for (int i = 1; i < ISLES; i++) {
					const std::string f = e + ISLE[i].dir + "/" + ISLE[i].dir + ".gltf";
					if (!exists(f)) continue;
					isleM[i - 1].loadFromFile(f, vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
					isleOk[i] = true;
					extra++;
				}
				say("[DragonFight] islands: %d variants", 1 + extra);
			}
			const std::string a = getAssetPath() + "models/dragonfight/hazards/";
			if (exists(a + "shark/shark.gltf") && exists(a + "cloud/cloud.gltf") && exists(a + "spinner/spinner.gltf")) {
				actShark.loadFromFile(a + "shark/shark.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				actCloud.loadFromFile(a + "cloud/cloud.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				actSpinner.loadFromFile(a + "spinner/spinner.gltf", vulkanDevice, queue, vkglTF::FileLoadingFlags::None);
				hasAct = true;
			}
			say("[DragonFight] hazard models: %s", hasAct ? "ok" : "missing (simple shapes)");
			say("[DragonFight] scenery models: %s", hasEnv ? "ok" : "missing (boxes)");
		}
		say("[DragonFight] animation clips: pip %zu (%s), thornback %zu (%s)", pip.clips.size(), pa ? "ok" : "missing", thorn.clips.size(), ta ? "ok" : "missing");
		say("[DragonFight] models: pip %zu joints, thornback %zu joints", pip.skin ? pip.skin->joints.size() : 0, thorn.skin ? thorn.skin->joints.size() : 0);
	}

	void setupDescriptors()
	{
		const VkDeviceSize align = vulkanDevice->properties.limits.minUniformBufferOffsetAlignment;
		instStride = (sizeof(InstUBO) + align - 1) & ~(align - 1);
		for (uint32_t i = 0; i < maxConcurrentFrames; i++) {
			VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &sceneBuf[i], sizeof(SceneUBO)));
			VK_CHECK_RESULT(sceneBuf[i].map());
			VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &instBuf[i], instStride * MAX_INST));
			VK_CHECK_RESULT(instBuf[i].map());
		}
		std::vector<VkDescriptorPoolSize> sizes = {
			vks::initializers::descriptorPoolSize(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, maxConcurrentFrames),
			vks::initializers::descriptorPoolSize(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, maxConcurrentFrames),
			vks::initializers::descriptorPoolSize(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 + 13 * maxConcurrentFrames),
			vks::initializers::descriptorPoolSize(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, maxConcurrentFrames),
		};
		if (rtSupported) sizes.push_back(vks::initializers::descriptorPoolSize(VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, maxConcurrentFrames));
		VkDescriptorPoolCreateInfo poolInfo = vks::initializers::descriptorPoolCreateInfo(sizes, maxConcurrentFrames * 3 + 1);
		VK_CHECK_RESULT(vkCreateDescriptorPool(device, &poolInfo, nullptr, &descriptorPool));
		auto b0 = vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0);
		auto l0 = vks::initializers::descriptorSetLayoutCreateInfo(&b0, 1);
		VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &l0, nullptr, &sceneLayout));
		auto b1 = vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, 0);
		auto l1 = vks::initializers::descriptorSetLayoutCreateInfo(&b1, 1);
		VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &l1, nullptr, &instLayout));
		auto b2 = vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, 0);
		auto l2 = vks::initializers::descriptorSetLayoutCreateInfo(&b2, 1);
		VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &l2, nullptr, &texLayout));
		if (hasBackdrop) {
			auto a2 = vks::initializers::descriptorSetAllocateInfo(descriptorPool, &texLayout, 1);
			VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &a2, &backSet));
			auto w2 = vks::initializers::writeDescriptorSet(backSet, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 0, &backTex.descriptor);
			vkUpdateDescriptorSets(device, 1, &w2, 0, nullptr);
		}
		if (rtSupported && hasBackdrop) setupRayTracing();
		else rtSupported = false;
		for (uint32_t i = 0; i < maxConcurrentFrames; i++) {
			auto a0 = vks::initializers::descriptorSetAllocateInfo(descriptorPool, &sceneLayout, 1);
			VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &a0, &sceneSet[i]));
			auto w0 = vks::initializers::writeDescriptorSet(sceneSet[i], VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 0, &sceneBuf[i].descriptor);
			vkUpdateDescriptorSets(device, 1, &w0, 0, nullptr);
			auto a1 = vks::initializers::descriptorSetAllocateInfo(descriptorPool, &instLayout, 1);
			VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &a1, &instSet[i]));
			VkDescriptorBufferInfo bi{ instBuf[i].buffer, 0, sizeof(InstUBO) };
			auto w1 = vks::initializers::writeDescriptorSet(instSet[i], VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 0, &bi);
			vkUpdateDescriptorSets(device, 1, &w1, 0, nullptr);
		}
	}

	/* ---------------- ray-traced reflections ---------------- */
	uint64_t addrOf(VkBuffer b)
	{
		VkBufferDeviceAddressInfo i{ .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = b };
		return vkGetBufferDeviceAddress(device, &i);
	}
	void createAccel(AccelS &as, VkAccelerationStructureTypeKHR type, VkDeviceSize size)
	{
		VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
			VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &as.buf, size));
		VkAccelerationStructureCreateInfoKHR ci{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, .buffer = as.buf.buffer, .size = size, .type = type };
		VK_CHECK_RESULT(vkCreateAccelerationStructureKHR(device, &ci, nullptr, &as.h));
		VkAccelerationStructureDeviceAddressInfoKHR ai{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, .accelerationStructure = as.h };
		as.addr = vkGetAccelerationStructureDeviceAddressKHR(device, &ai);
	}
	void destroyAccel(AccelS &as)
	{
		if (as.h) vkDestroyAccelerationStructureKHR(device, as.h, nullptr);
		as.buf.destroy();
		as.h = VK_NULL_HANDLE;
	}
	static VkAccelerationStructureGeometryKHR triGeometry(uint64_t v, VkDeviceSize stride, uint32_t maxVertex, uint64_t i)
	{
		VkAccelerationStructureGeometryKHR g{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, .geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR };
		g.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
		g.geometry.triangles = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT };
		g.geometry.triangles.vertexData.deviceAddress = v;
		g.geometry.triangles.vertexStride = stride;
		g.geometry.triangles.maxVertex = maxVertex;
		g.geometry.triangles.indexType = VK_INDEX_TYPE_UINT32;
		g.geometry.triangles.indexData.deviceAddress = i;
		return g;
	}
	VkAccelerationStructureBuildSizesInfoKHR sizesFor(const VkAccelerationStructureGeometryKHR &g, uint32_t prims, VkAccelerationStructureTypeKHR type, VkBuildAccelerationStructureFlagsKHR flags)
	{
		VkAccelerationStructureBuildGeometryInfoKHR bi{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, .type = type, .flags = flags,
			.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, .geometryCount = 1, .pGeometries = &g };
		VkAccelerationStructureBuildSizesInfoKHR sz{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
		vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, &prims, &sz);
		return sz;
	}
	/* A static BLAS, built once on its own command buffer */
	void buildStaticBlas(AccelS &as, const VkAccelerationStructureGeometryKHR &g, uint32_t prims)
	{
		const auto fl = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		auto sz = sizesFor(g, prims, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, fl);
		createAccel(as, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, sz.accelerationStructureSize);
		vks::Buffer scratch;
		VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &scratch, sz.buildScratchSize + 256));
		VkAccelerationStructureBuildGeometryInfoKHR bi{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, .type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
			.flags = fl, .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, .dstAccelerationStructure = as.h, .geometryCount = 1, .pGeometries = &g };
		bi.scratchData.deviceAddress = (addrOf(scratch.buffer) + 255) & ~255ull;
		VkAccelerationStructureBuildRangeInfoKHR range{ .primitiveCount = prims };
		const VkAccelerationStructureBuildRangeInfoKHR *pr = &range;
		VkCommandBuffer c = vulkanDevice->createCommandBuffer(VK_COMMAND_BUFFER_LEVEL_PRIMARY, true);
		vkCmdBuildAccelerationStructuresKHR(c, 1, &bi, &pr);
		vulkanDevice->flushCommandBuffer(c, queue);
		scratch.destroy();
	}
	VkAccelerationStructureGeometryKHR modelGeometry(vkglTF::Model &m, uint64_t vtx, VkDeviceSize stride)
	{
		return triGeometry(vtx, stride, (uint32_t)m.vertices.count - 1, addrOf(m.indices.buffer));
	}
	const VkDescriptorImageInfo *texInfo(vkglTF::Model &m)
	{
		return (!m.materials.empty() && m.materials[0].baseColorTexture) ? &m.materials[0].baseColorTexture->descriptor : &backTex.descriptor;
	}
	void setupRayTracing()
	{
		// static scenery and the balloon sphere
		if (hasEnv) {
			buildStaticBlas(blasTower, modelGeometry(envTower, addrOf(envTower.vertices.buffer), sizeof(vkglTF::Vertex)), envTower.indices.count / 3);
			buildStaticBlas(blasPlat, modelGeometry(envPlat, addrOf(envPlat.vertices.buffer), sizeof(vkglTF::Vertex)), envPlat.indices.count / 3);
			for (int i = 1; i < ISLES; i++)
				if (isleOk[i]) buildStaticBlas(blasIsle[i - 1], modelGeometry(isleM[i - 1], addrOf(isleM[i - 1].vertices.buffer), sizeof(vkglTF::Vertex)), isleM[i - 1].indices.count / 3);
			buildStaticBlas(blasCastle, modelGeometry(envCastle, addrOf(envCastle.vertices.buffer), sizeof(vkglTF::Vertex)), envCastle.indices.count / 3);
		}
		buildStaticBlas(blasBalloon, triGeometry(addrOf(vbuf.buffer), sizeof(PV), (uint32_t)pv.size() - 1, addrOf(ibuf.buffer) + sSphere.first * 4ull), sSphere.count / 3);
		// one skinned-dragon slot per dragon drawn: its skinned vertices and its BLAS (rebuilt every frame)
		const auto dyn = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
		VkDeviceSize asSize = 0, maxVerts = 0;
		for (Dragon *d : { &pip, &thorn }) {
			auto g = modelGeometry(d->model, 0, 32);
			auto sz = sizesFor(g, d->model.indices.count / 3, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, dyn);
			asSize = std::max(asSize, sz.accelerationStructureSize);
			slotScratch = std::max<VkDeviceSize>(slotScratch, (sz.buildScratchSize + 255) & ~255ull);
			maxVerts = std::max(maxVerts, (VkDeviceSize)d->model.vertices.count);
		}
		for (auto &sl : rtSlots) {
			VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &sl.verts, maxVerts * 32));
			createAccel(sl.blas, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, asSize);
		}
		// the TLAS, rebuilt every frame from up to MAX_TLAS instances
		VkAccelerationStructureGeometryKHR tg{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, .geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR };
		tg.geometry.instances = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, .arrayOfPointers = VK_FALSE };
		auto tsz = sizesFor(tg, MAX_TLAS, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR);
		createAccel(tlas, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, tsz.accelerationStructureSize);
		VkDeviceSize scratchSize = std::max<VkDeviceSize>(slotScratch * MAX_RT_DRAGONS, (tsz.buildScratchSize + 255) & ~255ull) + 256;
		VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &rtScratch, scratchSize));
		for (uint32_t f = 0; f < maxConcurrentFrames; f++) {
			VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &tlasInst[f], MAX_TLAS * sizeof(VkAccelerationStructureInstanceKHR)));
			VK_CHECK_RESULT(tlasInst[f].map());
			VK_CHECK_RESULT(vulkanDevice->createBuffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
				&rtTable[f], MAX_TLAS * sizeof(RtInstGPU)));
			VK_CHECK_RESULT(rtTable[f].map());
			memset(rtTable[f].mapped, 0, MAX_TLAS * sizeof(RtInstGPU));
		}
		// the water's descriptor sets: TLAS, instance table, the six textures
		std::array<VkDescriptorSetLayoutBinding, 3> wb = {
			vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, VK_SHADER_STAGE_FRAGMENT_BIT, 0),
			vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT, 1),
			vks::initializers::descriptorSetLayoutBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, 2, 13) };
		auto wl = vks::initializers::descriptorSetLayoutCreateInfo(wb.data(), (uint32_t)wb.size());
		VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &wl, nullptr, &waterSetLayout));
		// 0 pip, 1 thornback, 2 tower, 3 first island, 4 castle, 5 backdrop, 6-12 islands 1-7 (water.frag tex[])
		std::array<VkDescriptorImageInfo, 13> ti;
		ti.fill(backTex.descriptor);
		ti[0] = *texInfo(pip.model); ti[1] = *texInfo(thorn.model);
		if (hasEnv) { ti[2] = *texInfo(envTower); ti[3] = *texInfo(envPlat); ti[4] = *texInfo(envCastle); }
		for (int i = 1; i < ISLES; i++) if (isleOk[i]) ti[5 + i] = *texInfo(isleM[i - 1]);
		for (uint32_t f = 0; f < maxConcurrentFrames; f++) {
			auto a = vks::initializers::descriptorSetAllocateInfo(descriptorPool, &waterSetLayout, 1);
			VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &a, &waterSet[f]));
			VkWriteDescriptorSetAccelerationStructureKHR asw{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, .accelerationStructureCount = 1, .pAccelerationStructures = &tlas.h };
			VkWriteDescriptorSet w0{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = &asw, .dstSet = waterSet[f], .dstBinding = 0, .descriptorCount = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR };
			VkDescriptorBufferInfo tb{ rtTable[f].buffer, 0, VK_WHOLE_SIZE };
			auto w1 = vks::initializers::writeDescriptorSet(waterSet[f], VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, &tb);
			VkWriteDescriptorSet w2{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = waterSet[f], .dstBinding = 2, .descriptorCount = (uint32_t)ti.size(),
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = ti.data() };
			std::array<VkWriteDescriptorSet, 3> ws = { w0, w1, w2 };
			vkUpdateDescriptorSets(device, (uint32_t)ws.size(), ws.data(), 0, nullptr);
		}
		say("[DragonFight] ray tracing ready: %d dragon slots, TLAS of %d", MAX_RT_DRAGONS, MAX_TLAS);
	}
	void destroyRayTracing()
	{
		if (!rtSupported) return;
		for (auto *a : { &blasTower, &blasPlat, &blasCastle, &blasBalloon, &tlas }) destroyAccel(*a);
		for (auto &a : blasIsle) if (a.h) destroyAccel(a);
		for (auto &sl : rtSlots) { destroyAccel(sl.blas); sl.verts.destroy(); }
		rtScratch.destroy();
		for (auto &b : tlasInst) b.destroy();
		for (auto &b : rtTable) b.destroy();
		for (auto p : { pSkinCS, pWater }) if (p) vkDestroyPipeline(device, p, nullptr);
		for (auto l : { skinCSLayout, waterLayout }) if (l) vkDestroyPipelineLayout(device, l, nullptr);
		if (waterSetLayout) vkDestroyDescriptorSetLayout(device, waterSetLayout, nullptr);
	}
	static void memBarrier(VkCommandBuffer c, VkPipelineStageFlags src, VkAccessFlags srcA, VkPipelineStageFlags dst, VkAccessFlags dstA)
	{
		VkMemoryBarrier mb{ .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = srcA, .dstAccessMask = dstA };
		vkCmdPipelineBarrier(c, src, dst, 0, 1, &mb, 0, nullptr, 0, nullptr);
	}
	/* Between the opaque pass and the sea: skin the dragons drawn this frame, rebuild their
	 * BLASes and the TLAS of everything the sea can reflect. */
	void recordRayTracingPrep()
	{
		const auto AS_RW = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
		const auto AS_STAGE = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
		// the previous frame's sea may still be tracing what we are about to rebuild
		memBarrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | AS_STAGE, VK_ACCESS_SHADER_READ_BIT | AS_RW,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | AS_STAGE, VK_ACCESS_SHADER_WRITE_BIT | AS_RW);
		const size_t nd = std::min(rtDragons.size(), (size_t)MAX_RT_DRAGONS);
		if (nd) {
			vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pSkinCS);
			for (size_t i = 0; i < nd; i++) {
				const RtDragon &r = rtDragons[i];
				uint32_t off = (uint32_t)(instStride * r.slot);
				vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, skinCSLayout, 0, 1, &instSet[currentBuffer], 1, &off);
				struct { uint64_t src, dst; uint32_t count; } pc{ addrOf(r.d->model.vertices.buffer), addrOf(rtSlots[i].verts.buffer), (uint32_t)r.d->model.vertices.count };
				vkCmdPushConstants(cb, skinCSLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 20, &pc);
				vkCmdDispatch(cb, (pc.count + 63) / 64, 1, 1);
			}
			memBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, AS_STAGE, VK_ACCESS_SHADER_READ_BIT | AS_RW);
			std::vector<VkAccelerationStructureGeometryKHR> geo(nd);
			std::vector<VkAccelerationStructureBuildGeometryInfoKHR> bis(nd);
			std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(nd);
			std::vector<const VkAccelerationStructureBuildRangeInfoKHR *> pr(nd);
			const uint64_t sBase = (addrOf(rtScratch.buffer) + 255) & ~255ull;
			for (size_t i = 0; i < nd; i++) {
				Dragon *d = rtDragons[i].d;
				geo[i] = modelGeometry(d->model, addrOf(rtSlots[i].verts.buffer), 32);
				bis[i] = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, .type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
					.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR, .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
					.dstAccelerationStructure = rtSlots[i].blas.h, .geometryCount = 1, .pGeometries = &geo[i] };
				bis[i].scratchData.deviceAddress = sBase + slotScratch * i;
				ranges[i] = { .primitiveCount = (uint32_t)d->model.indices.count / 3 };
				pr[i] = &ranges[i];
			}
			vkCmdBuildAccelerationStructuresKHR(cb, (uint32_t)nd, bis.data(), pr.data());
			memBarrier(cb, AS_STAGE, AS_RW, AS_STAGE, AS_RW);
		}
		// instances and their table entries
		auto *inst = (VkAccelerationStructureInstanceKHR *)tlasInst[currentBuffer].mapped;
		auto *tab = (RtInstGPU *)rtTable[currentBuffer].mapped;
		uint32_t n = 0;
		auto put = [&](uint64_t blas, const glm::mat4 &M, const RtInstGPU &e) {
			if (n >= MAX_TLAS) return;
			VkAccelerationStructureInstanceKHR in{};
			glm::mat4 tr = glm::transpose(M);
			memcpy(&in.transform, &tr, sizeof(VkTransformMatrixKHR));
			in.instanceCustomIndex = n;
			in.mask = 0xFF;
			in.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
			in.accelerationStructureReference = blas;
			inst[n] = in;
			tab[n] = e;
			n++;
		};
		auto entry = [](uint64_t idx, uint64_t pn, uint32_t pnStride, uint32_t nrmOff, uint64_t uv, uint32_t uvStride, int tex, int tier, glm::vec4 col) {
			RtInstGPU e{};
			e.idx[0] = (uint32_t)idx; e.idx[1] = (uint32_t)(idx >> 32);
			e.pn[0] = (uint32_t)pn; e.pn[1] = (uint32_t)(pn >> 32);
			e.uv[0] = (uint32_t)uv; e.uv[1] = (uint32_t)(uv >> 32);
			e.pnStride = pnStride; e.nrmOff = nrmOff; e.uvStride = uvStride; e.tex = tex; e.tier = tier;
			memcpy(e.color, &col, sizeof(e.color));
			return e;
		};
		const uint32_t VS = sizeof(vkglTF::Vertex) / 4;   // floats per glTF vertex; normal at 3, uv at 6
		for (size_t i = 0; i < nd; i++) {
			const RtDragon &r = rtDragons[i];
			uint64_t src = addrOf(r.d->model.vertices.buffer);
			put(rtSlots[i].blas.addr, r.world, entry(addrOf(r.d->model.indices.buffer), addrOf(rtSlots[i].verts.buffer), 8, 4, src + 24, VS,
				r.d == &pip ? 0 : 1, r.tier, glm::vec4(1)));
		}
		for (const RtStatic &st : rtStatics) {
			vkglTF::Model &m = st.kind == 0 ? envTower : st.kind == 1 ? isleModel(st.isle) : envCastle;
			const AccelS &b = st.kind == 0 ? blasTower : st.kind == 2 ? blasCastle : st.isle == 0 ? blasPlat : blasIsle[st.isle - 1];
			const int tex = st.kind == 0 ? 2 : st.kind == 2 ? 4 : st.isle == 0 ? 3 : 5 + st.isle;
			uint64_t v = addrOf(m.vertices.buffer);
			put(b.addr, st.M, entry(addrOf(m.indices.buffer), v, VS, 3, v + 24, VS, tex, 0, glm::vec4(1)));
		}
		const uint64_t sv = addrOf(vbuf.buffer), si = addrOf(ibuf.buffer) + sSphere.first * 4ull;
		for (const RtBall &bl : rtBalls) put(blasBalloon.addr, bl.M, entry(si, sv, 6, 3, 0, 0, -1, 0, bl.col));
		// the TLAS
		VkAccelerationStructureGeometryKHR tg{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, .geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR };
		tg.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
		tg.geometry.instances = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, .arrayOfPointers = VK_FALSE };
		tg.geometry.instances.data.deviceAddress = addrOf(tlasInst[currentBuffer].buffer);
		VkAccelerationStructureBuildGeometryInfoKHR tb{ .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, .type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
			.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, .mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
			.dstAccelerationStructure = tlas.h, .geometryCount = 1, .pGeometries = &tg };
		tb.scratchData.deviceAddress = (addrOf(rtScratch.buffer) + 255) & ~255ull;
		VkAccelerationStructureBuildRangeInfoKHR trange{ .primitiveCount = n };
		const VkAccelerationStructureBuildRangeInfoKHR *tpr = &trange;
		vkCmdBuildAccelerationStructuresKHR(cb, 1, &tb, &tpr);
		memBarrier(cb, AS_STAGE, VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_SHADER_READ_BIT);
	}
	/* Carry on drawing into the same image and depth after the break for the ray tracing work */
	void resumeRendering()
	{
		VkRenderingAttachmentInfoKHR ca{ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR, .imageView = swapChain.imageViews[currentImageIndex],
			.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
		VkRenderingAttachmentInfoKHR da{ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR, .imageView = depthStencil.view,
			.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
		VkRenderingInfoKHR ri{ .sType = VK_STRUCTURE_TYPE_RENDERING_INFO_KHR, .renderArea = { { 0, 0 }, { width, height } }, .layerCount = 1,
			.colorAttachmentCount = 1, .pColorAttachments = &ca, .pDepthAttachment = &da, .pStencilAttachment = &da };
		vkCmdBeginRendering(cb, &ri);
		VkViewport vp = vks::initializers::viewport((float)width, (float)height, 0.0f, 1.0f);
		vkCmdSetViewport(cb, 0, 1, &vp);
		VkRect2D sc = vks::initializers::rect2D(width, height, 0, 0);
		vkCmdSetScissor(cb, 0, 1, &sc);
	}
	void drawSea()
	{
		PC pc{ TRS({ 0, Y(WATER), -16 }, { 110, 1, 46 }), glm::vec4(lin(0x5b8ba3), 1), { 1, rtOn ? 1.f : 0.f, Y(WATER), 1 } };
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pWater);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, waterLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, waterLayout, 1, 1, &waterSet[currentBuffer], 0, nullptr);
		vkCmdPushConstants(cb, waterLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PC), &pc);
		vkCmdDrawIndexed(cb, sGrid.count, 1, sGrid.first, 0, 0);
		bindPrim();
	}

	void preparePipelines()
	{
		VkPushConstantRange pcr{ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PC) };
		auto pl = vks::initializers::pipelineLayoutCreateInfo(&sceneLayout, 1);
		pl.pushConstantRangeCount = 1;
		pl.pPushConstantRanges = &pcr;
		VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pl, nullptr, &primLayout));
		std::array<VkDescriptorSetLayout, 3> sl = { sceneLayout, instLayout, vkglTF::descriptorSetLayoutImage };
		auto pl2 = vks::initializers::pipelineLayoutCreateInfo(sl.data(), 3);
		VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pl2, nullptr, &skinLayout));

		auto ia = vks::initializers::pipelineInputAssemblyStateCreateInfo(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, VK_FALSE);
		auto rs = vks::initializers::pipelineRasterizationStateCreateInfo(VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_COUNTER_CLOCKWISE, 0);
		auto ba = vks::initializers::pipelineColorBlendAttachmentState(0xf, VK_FALSE);
		auto cbs = vks::initializers::pipelineColorBlendStateCreateInfo(1, &ba);
		auto ds = vks::initializers::pipelineDepthStencilStateCreateInfo(VK_TRUE, VK_TRUE, VK_COMPARE_OP_LESS_OR_EQUAL);
		auto vp = vks::initializers::pipelineViewportStateCreateInfo(1, 1, 0);
		auto ms = vks::initializers::pipelineMultisampleStateCreateInfo(VK_SAMPLE_COUNT_1_BIT, 0);
		std::vector<VkDynamicState> dyn = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		auto dy = vks::initializers::pipelineDynamicStateCreateInfo(dyn);
		VkPipelineRenderingCreateInfo rci{ .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1,
			.pColorAttachmentFormats = &swapChain.colorFormat, .depthAttachmentFormat = depthFormat, .stencilAttachmentFormat = depthFormat };
		std::array<VkPipelineShaderStageCreateInfo, 2> st;
		VkPipelineVertexInputStateCreateInfo emptyVI = vks::initializers::pipelineVertexInputStateCreateInfo();
		VkGraphicsPipelineCreateInfo ci{ .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &rci, .stageCount = 2, .pStages = st.data(),
			.pVertexInputState = &emptyVI, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
			.pDepthStencilState = &ds, .pColorBlendState = &cbs, .pDynamicState = &dy, .layout = primLayout };
		const std::string sp = getShadersPath() + "dragonfight/";
		// sky: a full-screen triangle behind everything
		st = { loadShader(sp + "sky.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "sky.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
		ds.depthTestEnable = VK_FALSE; ds.depthWriteEnable = VK_FALSE;
		VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pSky));
		ds.depthTestEnable = VK_TRUE; ds.depthWriteEnable = VK_TRUE;
		// painted backdrop: a textured quad far behind the sea
		{
			std::array<VkDescriptorSetLayout, 2> bl = { sceneLayout, texLayout };
			auto pl3 = vks::initializers::pipelineLayoutCreateInfo(bl.data(), 2);
			pl3.pushConstantRangeCount = 1;
			pl3.pPushConstantRanges = &pcr;
			VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pl3, nullptr, &backLayout));
			ci.layout = backLayout;
			st = { loadShader(sp + "backdrop.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "backdrop.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
			VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pBack));
			ci.layout = primLayout;
		}
		// environment primitives
		VkVertexInputBindingDescription bind{ 0, sizeof(PV), VK_VERTEX_INPUT_RATE_VERTEX };
		std::array<VkVertexInputAttributeDescription, 2> attrs = { VkVertexInputAttributeDescription{ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
			VkVertexInputAttributeDescription{ 1, 0, VK_FORMAT_R32G32B32_SFLOAT, sizeof(glm::vec3) } };
		VkPipelineVertexInputStateCreateInfo vi = vks::initializers::pipelineVertexInputStateCreateInfo();
		vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind;
		vi.vertexAttributeDescriptionCount = 2; vi.pVertexAttributeDescriptions = attrs.data();
		ci.pVertexInputState = &vi;
		st = { loadShader(sp + "prim.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "prim.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
		VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pPrim));
		if (rtSupported) {
			// the sea with ray-traced reflections: prim.vert's waves, water.frag
			std::array<VkDescriptorSetLayout, 2> wl = { sceneLayout, waterSetLayout };
			auto pw = vks::initializers::pipelineLayoutCreateInfo(wl.data(), 2);
			pw.pushConstantRangeCount = 1;
			pw.pPushConstantRanges = &pcr;
			VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pw, nullptr, &waterLayout));
			ci.layout = waterLayout;
			st = { loadShader(sp + "prim.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "water.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
			VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pWater));
			ci.layout = primLayout;
			st = { loadShader(sp + "prim.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "prim.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
			// skinning for the acceleration structures
			VkPushConstantRange cr{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 20 };
			auto pc2 = vks::initializers::pipelineLayoutCreateInfo(&instLayout, 1);
			pc2.pushConstantRangeCount = 1;
			pc2.pPushConstantRanges = &cr;
			VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pc2, nullptr, &skinCSLayout));
			VkComputePipelineCreateInfo cci{ .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
				.stage = loadShader(sp + "skin_rt.comp.spv", VK_SHADER_STAGE_COMPUTE_BIT), .layout = skinCSLayout };
			VK_CHECK_RESULT(vkCreateComputePipelines(device, pipelineCache, 1, &cci, nullptr, &pSkinCS));
		}
		ba.blendEnable = VK_TRUE;
		ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; ba.colorBlendOp = VK_BLEND_OP_ADD;
		ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; ba.alphaBlendOp = VK_BLEND_OP_ADD;
		ds.depthWriteEnable = VK_FALSE;
		VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pBlend));
		ba.blendEnable = VK_FALSE; ds.depthWriteEnable = VK_TRUE;
		// skinned dragons
		ci.pVertexInputState = vkglTF::Vertex::getPipelineVertexInputState({ vkglTF::VertexComponent::Position, vkglTF::VertexComponent::Normal,
			vkglTF::VertexComponent::UV, vkglTF::VertexComponent::Joint0, vkglTF::VertexComponent::Weight0 });
		ci.layout = skinLayout;
		st = { loadShader(sp + "skin.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "skin.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
		VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pSkin));
		st = { loadShader(sp + "mesh.vert.spv", VK_SHADER_STAGE_VERTEX_BIT), loadShader(sp + "skin.frag.spv", VK_SHADER_STAGE_FRAGMENT_BIT) };
		VK_CHECK_RESULT(vkCreateGraphicsPipelines(device, pipelineCache, 1, &ci, nullptr, &pMesh));
	}

	void prepare() override
	{
		VulkanExampleBase::prepare();
		loadAssets();
		buildGeometry();
		setupDescriptors();
		preparePipelines();
		loadBest();
		audioOn = audio_start(&Synth::fill, &sfx);
		pad_light_bar(120, 60, 200);
		setLevel(0);
#if defined(PS5_HOST_REFERENCE)
		hostTest();
#endif
		prepared = true;
		say("[DragonFight] ready: %ux%u, swapchain format %d", width, height, (int)swapChain.colorFormat);
	}

#if defined(PS5_HOST_REFERENCE)
	/* On the PC only: check the stage table, play every stage without drawing, and
	 * leave the stage named by DF_STAGE on screen for the picture. */
	void checkStages()
	{
		for (size_t i = 0; i < LAYOUTS.size(); i++) {
			std::vector<Rect> all = LEDGES;
			all.insert(all.end(), LAYOUTS[i].plats.begin(), LAYOUTS[i].plats.end());
			for (auto &d : LAYOUTS[i].spins)
				for (float k = -1; k <= 1.001f; k += .05f) {
					const float x = d.x + d.ax * k, y = d.y + d.ay * k, S = SPIN_ARM + SPIN_BALL;
					for (auto &q : all) {
						const float dx = std::max({ q.x - x, 0.f, x - q.x - q.w }), dy = std::max({ q.y - y, 0.f, y - q.y - q.h });
						const bool over = dx < S && y < q.y && (!q.ledge || q.y - y - S < 150);
						if (over || sqrtf(dx * dx + dy * dy) - S < 30) { say("[DragonFight] STAGE %zu: spinner %.0f,%.0f too near platform %.0f,%.0f", i + 1, x, y, q.x, q.y); break; }
					}
					for (float px : { 80.f, W - 80.f }) if (fabsf(x - px) < S + 20 && y + S > 335) say("[DragonFight] STAGE %zu: spinner over a starting ledge", i + 1);
				}
		}
	}
	void hostTest()
	{
		checkStages();
		if (getenv("DF_SOAK")) for (int w = 1; w <= 24; w++) {
			int scrum = 0, camping = 0, stuck = 0, bad = 0, cleared = 0, deaths = 0, b0 = 0, still = 0;
			for (int run = 0; run < 6; run++) {
				startGame(SOLO); wave = w - 1; startWave(); if (!run) b0 = bounces; livesP[0] = 1000;
				const int l0 = livesP[0];
				float px = 0, py = 0;
				for (int f = 0; f < 60 * 120 && mode == PLAY; f++) {
					// a simple player: get above the nearest rival, then drop on it
					Ent *t = nullptr; float bd = 1e9f;
					for (auto &e : E) if (e.st != GONE && e.st != FALL) { float d = fabsf(wdx(e.x - Pl[0].x)) + fabsf(e.y - Pl[0].y); if (d < bd) { bd = d; t = &e; } }
					const float ty = !t ? 200.f : t->st == FLY ? std::min(t->y - 75, 380.f) : std::min(t->y - 5, 415.f);
					steer[0] = t ? clampf(wdx(t->x - Pl[0].x) / 40, -1, 1) : 0;
					const bool camp = getenv("DF_CAMP") != nullptr;   // hugs the top, and only drops on what is right below
					if (camp && t && !(fabsf(wdx(t->x - Pl[0].x)) < 30 && t->y > Pl[0].y + 30)) flapEdge[0] = f % 12 == 0 && Pl[0].y > 85;
					else flapEdge[0] = f % 12 == 0 && (Pl[0].y > ty || Pl[0].y > 440);
					if (Pl[0].st == FLY && Pl[0].y < 130) { camping++; for (auto &e : E) if (e.st == FLY && e.y < 130 && fabsf(wdx(e.x - Pl[0].x)) < 90) { scrum++; break; } }
					update(1 / 60.f);
					for (Ent *e = &Pl[0]; e; e = nullptr) if (!std::isfinite(e->x + e->y + e->vx + e->vy)) bad++;
					for (auto &e : E) if (!std::isfinite(e.x + e.y + e.vx + e.vy) || (e.st != GONE && e.st != FALL && e.y > H + 60)) bad++;
					if (f % 300 == 0) { if (Pl[0].st == FLY && fabsf(wdx(Pl[0].x - px)) < 1 && fabsf(Pl[0].y - py) < 1) still++; px = Pl[0].x; py = Pl[0].y; }
				}
				if (mode == CLEAR) {
					cleared++;
					const bool up = Pl[0].st == FLY;
					const int bal = Pl[0].bal;
					for (int f = 0; f < 150; f++) { steer[0] = 1; update(1 / 60.f); }   // drop into the sea and drift
					if (up && (Pl[0].st != FLY || Pl[0].bal != bal)) say("[DragonFight] STAGE %d: hurt after the wave was cleared", stageOf(w) + 1);
				} else stuck++;
				deaths += l0 - livesP[0];
			}
			say("[DragonFight] soak wave %d: stage %d loop %d rivals %zu spinners %zu, cleared %d/6 in 2 min, deaths %d, bounces %d, still %d, bad %d, at top %d s, scrum %d s, arrows %d hit %d",
				w, stageOf(w) + 1, loopOf(w), E.size(), spins.size(), cleared, deaths, bounces - b0, still, bad, camping / 60, scrum / 60, arrowShots, arrowHits);
			arrowShots = arrowHits = 0;
			(void)stuck;
		}
		if (const char *st = getenv("DF_STAGE")) { startGame(SOLO); wave = atoi(st) - 1; startWave(); steer[0] = 0; arrows = { { -30, 40, 420, 1.1f }, { W + 30, 70, -420, 2.25f } }; }   // arrows for the picture
		else { mode = TITLE; E.clear(); hasP[0] = hasP[1] = false; setLevel(0); pal = 0; }
	}
#endif

	/* ---------------- persistence ---------------- */
	std::string bestPath() { return vks::tools::resourcePath.empty() ? std::string("dragonfight_best.txt") : vks::tools::resourcePath + "/dragonfight_best.txt"; }
	void loadBest()
	{
		if (FILE *f = fopen(bestPath().c_str(), "r")) { if (fscanf(f, "%d", &best) != 1) best = 0; fclose(f); }
	}
	void saveBest()
	{
		if (FILE *f = fopen(bestPath().c_str(), "w")) { fprintf(f, "%d\n", best); fclose(f); }
	}

	/* ---------------- game logic (the browser version's rules) ---------------- */
	void setLevel(int idx, int loop = 0)
	{
		const Layout &L = LAYOUTS[idx % LAYOUTS.size()];
		PL = LEDGES;
		PL.insert(PL.end(), L.plats.begin(), L.plats.end());
		clouds.clear();
		for (auto &c : L.clouds) clouds.push_back({ c, 0 });
		spins.clear();
		for (auto &d : L.spins) {
			Spinner s;
			s.d = d; s.p = { d.x, d.y };
			s.a = .8f + 1.1f * spins.size();
			s.base = s.w = d.dir * (1.5f + .12f * idx) * std::min(1.8f, 1 + .25f * loop);
			spins.push_back(s);
		}
	}
	Ent mk(float x, float y, bool player)
	{
		Ent e; e.x = x; e.y = y; e.player = player; e.bal = player ? 2 : 1; e.t = rnd(0, 9); e.tx = x; e.ty = y;
		return e;
	}
	void spawnPlayer(int i)
	{
		Pl[i] = mk(i == 0 ? 80.f : W - 80.f, 418, true);
		Pl[i].pid = i; Pl[i].inv = 2.5f; Pl[i].face = i == 0 ? 1 : -1; Pl[i].yaw = i == 0 ? .75f : -.75f;
		hasP[i] = true;
	}
	bool flying(int i) const { return hasP[i] && Pl[i].st == FLY; }
	int playerOf(const Ent *e) const { return e == &Pl[0] ? 0 : e == &Pl[1] ? 1 : -1; }
	static uint32_t balloonCol(int pid) { return pid == 1 ? 0x4d9bffu : 0xff4d5eu; }
	void physics(Ent &e, float dt)
	{
		e.x += e.vx * dt; e.y += e.vy * dt;
		const float top = (e.st == FLY && e.bal > 0) ? 78.f : 12.f, hw = 11, hh = 12;
		if (e.y - top < 0) { e.y = top; e.vy = fabsf(e.vy) * .5f; }
		e.g = false;
		for (auto &q : PL)
			for (float off : { 0.f, -W, W }) {
				float x = e.x + off;
				if (x + hw <= q.x || x - hw >= q.x + q.w || e.y + hh <= q.y || e.y - top >= q.y + q.h) continue;
				float pt = e.y + hh - q.y, pb = q.y + q.h - (e.y - top), pl = x + hw - q.x, pr = q.x + q.w - (x - hw);
				float m = std::min(std::min(pt, pb), std::min(pl, pr));
				if (m == pt) { e.y = q.y - hh; if (e.vy > 0) e.vy = 0; e.g = true; }
				else if (m == pb) { e.y = q.y + q.h + top; e.vy = fabsf(e.vy) * .5f + 10; }
				else if (m == pl) { e.x -= pl; e.vx = -fabsf(e.vx) * .7f; }
				else { e.x += pr; e.vx = fabsf(e.vx) * .7f; }
			}
		if (e.x < 0) e.x += W; else if (e.x >= W) e.x -= W;
	}
	/* ---- spinners ---- */
	void upSpinners(float dt)
	{
		for (auto &s : spins) {
			s.t += dt;
			if (s.d.per > 0) {
				const float k = glm::two_pi<float>() / s.d.per * std::min(1.5f, 1 + .15f * loopOf(wave));
				s.p = glm::vec2(s.d.x, s.d.y) + glm::vec2(s.d.ax, s.d.ay) * sinf(s.t * k);
				s.v = glm::vec2(s.d.ax, s.d.ay) * (cosf(s.t * k) * k);
			}
			s.w += (s.base - s.w) * std::min(1.f, dt * 1.3f);   // a hit speeds it up; it settles again
			s.a = fmodf(s.a + s.w * dt, glm::two_pi<float>());
			s.hit = std::max(0.f, s.hit - dt * 4);
		}
	}
	/* Does a circle touch the spinner? n: the way out, pen: how deep, surf: the speed of the part touched */
	static bool touchSpinner(const Spinner &s, glm::vec2 c, float r, glm::vec2 &n, float &pen, glm::vec2 &surf)
	{
		const glm::vec2 d(wdx(c.x - s.p.x), c.y - s.p.y), dir(cosf(s.a), sinf(s.a));
		if (glm::dot(d, d) > (SPIN_ARM + SPIN_BALL + r) * (SPIN_ARM + SPIN_BALL + r)) return false;
		pen = 0;
		auto part = [&](glm::vec2 q, float pr) {
			const glm::vec2 o = d - q;
			const float l = glm::length(o), k = pr + r - l;
			if (k <= pen) return;
			pen = k; n = l > 1e-3f ? o / l : glm::vec2(0, -1);
			const glm::vec2 at = q + n * pr;
			surf = s.v + s.w * glm::vec2(-at.y, at.x);
		};
		part(dir * SPIN_ARM, SPIN_BALL);
		part(-dir * SPIN_ARM, SPIN_BALL);
		part(dir * clampf(glm::dot(d, dir), -SPIN_ARM, SPIN_ARM), SPIN_BAR);
		part({ 0, 0 }, SPIN_HUB);
		return pen > 0;
	}
	/* Dragons bounce off by the body or the balloons; nothing pops, but it can throw them anywhere */
	void bounceOff(Ent &e, float dt)
	{
		if (e.bonk > 0) e.bonk -= dt;
		if (e.st != FLY) return;   // one under a parachute drifts past, or it would bounce on top for ages
		for (auto &s : spins)
			for (int part = 0; part < 2; part++) {
				const float r = part == 0 ? 14.f : e.bal > 1 ? 19.f : 13.f;
				glm::vec2 n, surf;
				float pen;
				if (!touchSpinner(s, { e.x, e.y - (part ? 62.f : 2.f) }, r, n, pen, surf)) continue;
				glm::vec2 v(e.vx, e.vy);
				const float in = glm::dot(v - surf, n);
				if (in < 0) v -= n * (1.7f * in);
				const float out = glm::dot(v, n);
				if (out < 165) v += n * (165 - out);
				e.x += n.x * pen; e.y += n.y * pen;
				e.vx = clampf(v.x, -260, 260); e.vy = clampf(v.y, -280, 240);
				if (e.x < 0) e.x += W; else if (e.x >= W) e.x -= W;
				if (e.bonk <= 0) {
					bounces++;
					s.hit = 1; s.w = clampf(s.w * 2.2f, -7, 7);
					sfx.boing();
					dust(e.x - n.x * r, e.y - (part ? 62.f : 2.f) - n.y * r, 4);
					if (e.player) { pad_player_vibrate(e.pid, .5f, .3f); rumbleP[e.pid] = std::max(rumbleP[e.pid], .12f); }
				}
				e.bonk = .15f;
			}
	}
	void addText(float x, float y, const std::string &s, uint32_t col = 0xffffff) { texts.push_back({ x, y, 0, s, col }); }
	void add(int n, float x, float y, uint32_t col = 0xffffff, int pid = 0) { scoreP[pid & 1] += n; addText(x, y, "+" + std::to_string(n), col); }
	void burst(float x, float y, glm::vec3 c, int n)
	{
		for (int i = 0; i < n; i++) {
			float a = rnd(0, 6.283f), s = rnd(60, 220);
			parts.push_back({ { x, y, 0 }, { cosf(a) * s, sinf(a) * s - 60, rnd(-140, 140) }, rnd(.5f, .9f), .9f, rnd(3, 6), rnd(0, 6), rnd(-12, 12), 420, c, 0 });
		}
	}
	void dust(float x, float y, int n)
	{
		for (int i = 0; i < n; i++) parts.push_back({ { x + rnd(-6, 6), y, rnd(-8, 8) }, { rnd(-40, 40), rnd(-30, -5), rnd(-30, 30) }, rnd(.3f, .5f), .5f, rnd(3, 5), 0, 0, 0, glm::vec3(1), 1 });
	}
	void splash(float x, bool big = false)
	{
		sfx.splash();
		for (int i = 0; i < (big ? 24 : 14); i++)
			parts.push_back({ { x + rnd(-10, 10), WATER, rnd(-10, 10) }, { rnd(-90, 90), rnd(-260, -90), rnd(-60, 60) }, rnd(.5f, .9f), .9f, rnd(2, 4.5f), 0, 0, 700, (i % 3) ? lin(0xd9f2ff) : glm::vec3(1), 1 });
	}
	void showBanner(const std::string &a, const std::string &b) { banner1 = a; banner2 = b; bannerT = 0; }

	void startWave()
	{
		wave++;
		const int stage = stageOf(wave);
		setLevel(stage, loopOf(wave));
		E.clear(); sparks.clear(); bubbles.clear(); arrows.clear(); campT = arrowCd = 0;
		fish = {};
		pal = (wave - 1) % 4;
		static const int counts[12] = { 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8 };
		int n = counts[std::min(11, wave - 1)];
		std::vector<Rect> isl;
		for (auto &q : PL) if (!q.ledge) isl.push_back(q);
		int per = (n + (int)isl.size() - 1) / (int)isl.size();
		E.reserve(8);
		for (int i = 0; i < n; i++) {
			const Rect &q = isl[i % isl.size()];
			int slot = i / (int)isl.size();
			Ent e = mk(q.x + q.w * (slot + 1) / (per + 1), q.y - 12, false);
			e.st = PUMP; e.bal = 0; e.timer = e.pmax = 1.6f + i * .35f; e.face = rnd(0, 1) < .5f ? -1 : 1;
			// pink, then teal, then gold rivals, a few more of the next colour every other wave
			e.tier = wave >= 11 ? (i % 4 ? 2 : 1) : wave >= 9 ? (i % 2 ? 2 : 1) : wave >= 7 ? (i % 3 == 0 ? 2 : 1)
				: wave >= 5 ? (i % 2 ? 0 : 1) : wave >= 3 ? (i % 3 == 0 ? 1 : 0) : 0;
			e.tierFrom = e.tier;
			E.push_back(e);
		}
		for (int i = 0; i < nPl; i++) if (livesP[i] >= 0 && (!hasP[i] || Pl[i].st == FLY)) spawnPlayer(i);
		sparkT = wave < 2 ? 22 : rnd(8, 14);
		mode = PLAY;
		showBanner("Wave " + std::to_string(wave), wave <= (int)LAYOUTS.size() ? LAYOUTS[stage].note : "Faster!");
		sfx.waveStart();
	}
	void startGame(GameType t)
	{
		gameType = t; nPl = t == SOLO ? 1 : 2;
		scoreP[0] = scoreP[1] = 0;
		livesP[0] = 2; livesP[1] = nPl > 1 ? 2 : -1;
		wave = 0; hasP[0] = hasP[1] = false; respawnP[0] = respawnP[1] = 0;
		parts.clear(); texts.clear(); paused = false;
		if (nPl > 1) pad_player_light_bar(1, 60, 140, 255);
		startWave();
	}
	void loseLife(int i)
	{
		livesP[i]--;
		if (livesP[0] < 0 && (nPl < 2 || livesP[1] < 0)) { gameOver(); return; }
		if (livesP[i] >= 0) respawnP[i] = .8f;
	}
	void gameOver()
	{
		mode = OVER; overT = 1.2f; sfx.over();
		const int top = std::max(scoreP[0], scoreP[1]);
		if (top > best) { best = top; saveBest(); }
	}
	/* From "Wave clear" to the next wave nothing can hurt a player */
	bool safe() const { return mode == CLEAR; }
	void killPlayer(int i)
	{
		if (safe()) return;
		Ent &p = Pl[i];
		sfx.die(); pad_player_vibrate(i, 1, 1); rumbleP[i] = .5f;
		p.st = DEAD; p.vy = -220; p.vx = 0; p.rot = 0; p.bal = 0; shake = 12;
	}
	void hurtPlayer(int i)
	{
		if (safe()) return;
		Ent &p = Pl[i];
		p.bal--; sfx.pop(); pad_player_vibrate(i, .8f, .5f); rumbleP[i] = .25f;
		burst(p.x, p.y - 60, lin(balloonCol(i)), 16); p.inv = .8f; shake = 8;
		if (p.bal <= 0) killPlayer(i); else p.vy = 60;
	}

	void upPlayer(int i, float dt)
	{
		if (!hasP[i]) return;
		Ent &p = Pl[i];
		p.t += dt; if (p.inv > 0) p.inv -= dt;
		if (p.st == DEAD) {
			p.vy += 700 * dt; p.y += p.vy * dt; p.rot += dt * 7;
			if (p.y > WATER && !p.spl) { p.spl = true; splash(p.x, true); }
			if (p.y > H + 40 && !p.done) { p.done = true; loseLife(i); }
			return;
		}
		if (p.st == GONE) { p.timer -= dt; if (p.timer <= 0 && !p.done) { p.done = true; loseLife(i); } return; }
		float dir = steer[i];
		if (fabsf(dir) > .2f) p.face = dir > 0 ? 1 : -1;
		const bool one = p.bal == 1;
		p.turbo -= dt;
		const bool flap = flapEdge[i] || (flapHeld[i] && p.turbo <= 0);
		if (flap) {
			p.vy = std::max(p.vy - (one ? 150.f : 178.f), -250.f); p.turbo = .2f; p.flapA = 1; p.sq = .8f;
			p.vx += dir * 30;
			sfx.flap();
			if (p.g) dust(p.x, p.y + 12, 4);
		}
		if (p.g && !flap) p.vx += (dir * 120 - p.vx) * std::min(1.f, dt * 10);
		else if (fabsf(dir) > .05f) p.vx += dir * 170 * dt;
		else p.vx *= 1 - .5f * dt;
		p.vx = clampf(p.vx, -170, 170);
		p.vy = std::min(p.vy + (one ? 430.f : 360.f) * dt, 230.f);
		bool wasG = p.g;
		physics(p, dt);
		if (p.g && !wasG && p.vy >= 0) dust(p.x, p.y + 12, 5);
		if (safe() && p.y + 12 > WATER - 6) { p.y = WATER - 18; p.vy = -230; splash(p.x); }   // the sea throws it back
		if (p.y + 12 > WATER + 6) { splash(p.x, true); p.st = GONE; p.timer = 1.2f; }
		p.flapA = std::max(0.f, p.flapA - dt * 4);
		p.sq += (1 - p.sq) * std::min(1.f, dt * 10);
	}

	/* Where a flying rival wants to be (tx, ty). Pink ones mostly wander. Teal and gold ones
	 * lead the player, strike from above, slip out from under it, and wait lower down for one
	 * that hugs the top, where nobody can get above anybody. */
	void think(Ent &e, float dt)
	{
		const Tier &T = TIER[e.tier];
		// nobody stays at the top: after a while, dive away and come back from below
		e.topT = e.y < 125 ? e.topT + dt : std::max(0.f, e.topT - dt * 2);
		if (e.dive <= 0 && e.topT > 1.8f - .3f * e.tier) {
			e.dive = rnd(1.4f, 2.4f); e.topT = 0;
			e.tx = e.x + (rnd(0, 1) < .5f ? -1.f : 1.f) * rnd(150, 280); e.ty = rnd(230, 360);
		}
		// an arrow is coming at this height: the tougher ones duck
		if (e.tier > 0)
			for (auto &a : arrows)
				if (e.dive <= 0 && fabsf(e.y - 62 - a.y) < 34 && (a.warn > 0 ? a.warn < .3f * e.tier : (e.x - a.x) * a.vx > 0)) { e.dive = 1.f; e.ty = a.y + 62 + 90; }
		if (e.dive > 0) { e.dive -= dt; if (e.dive <= 0) e.dec = 0; return; }
		e.dec -= dt;
		if (e.dec > 0) return;
		e.dec = rnd(.5f, 1.3f) * (1 - .25f * e.tier);
		const int k = (int)(&e - E.data());
		const float side = k % 2 ? 1.f : -1.f;
		Ent *tg = nullptr;
		float bd = 1e9f;
		for (int i = 0; i < 2; i++)
			if (flying(i)) { float d = fabsf(wdx(Pl[i].x - e.x)) + fabsf(Pl[i].y - e.y); if (d < bd) { bd = d; tg = &Pl[i]; } }
		if (!tg || rnd(0, 1) >= T.ag) { e.tx = rnd(0, W); e.ty = rnd(110, 380); }
		else {
			const float dx = wdx(tg->x - e.x), lead = tg->x + tg->vx * .22f * e.tier;
			const bool above = e.y < tg->y - 25;
			if (above) { e.tx = lead + rnd(-15, 15); e.ty = tg->y - 58; }                                        // strike
			else if (tg->y < 150) { e.tx = tg->x + side * rnd(150, 260); e.ty = rnd(210, 330); }                  // it hugs the top: wait lower, off to a side
			else if (e.tier > 0 && fabsf(dx) < 110) { e.tx = e.x - (dx >= 0 ? 1.f : -1.f) * rnd(140, 240); e.ty = tg->y - rnd(40, 80); }   // under it: slip out, then climb
			else { e.tx = (k % 3 == 2 ? tg->x + side * 130 : lead) + rnd(-30, 30); e.ty = tg->y - rnd(60, 100); } // climb above it; every third one from the side
			e.ty = std::max(e.ty, 95.f);
		}
		// keep apart from the other rivals
		for (auto &o : E)
			if (&o != &e && o.st == FLY && fabsf(wdx(o.x - e.x)) < 55 && fabsf(o.y - e.y) < 60 && &o < &e) { e.tx = e.x + (wdx(o.x - e.x) > 0 ? -120.f : 120.f); break; }
	}
	/* Staying at the top of the screen draws arrows: a warning at the edge, then one across the
	 * height of the balloons. They pop anyone's balloon; dropping lower avoids them. */
	void upArrows(float dt)
	{
		int who = -1;
		for (int i = 0; i < 2; i++) if (flying(i) && Pl[i].y < 135 && (who < 0 || Pl[i].y < Pl[who].y)) who = i;
		campT = who >= 0 ? campT + dt : std::max(0.f, campT - dt * 1.5f);
		if (arrowCd > 0) arrowCd -= dt;
		if (mode == PLAY && who >= 0 && arrowCd <= 0 && campT > std::max(1.8f, 3.2f - wave * .12f)) {
			const float sg = rnd(0, 1) < .5f ? -1.f : 1.f, sp = std::min(560.f, 380.f + wave * 15);
			const int n = wave >= 8 ? 2 : 1;   // later stages shoot from both sides
			for (int i = 0; i < n; i++) {
				const float d = i ? -sg : sg;
				arrows.push_back({ d > 0 ? -30.f : W + 30, clampf(Pl[who].y - 62 + i * 26, 14, 88), d * sp, 1.f + i * .45f });
			}
			arrowShots += n;
			arrowCd = 2.2f;
			sfx.warn();
		}
		for (auto &a : arrows) {
			if (a.warn > 0) { a.warn -= dt; if (a.warn <= 0) sfx.bow(); continue; }
			a.x += a.vx * dt;
			if (a.x < -60 || a.x > W + 60) a.dead = true;
			for (int i = 0; i < 2 && !a.dead; i++)
				if (flying(i) && Pl[i].inv <= 0 && fabsf(a.x - Pl[i].x) < 20 && fabsf(a.y - (Pl[i].y - 62)) < 17) { a.dead = true; arrowHits++; hurtPlayer(i); }
			for (auto &e : E)
				if (!a.dead && e.st == FLY && fabsf(a.x - e.x) < 18 && fabsf(a.y - (e.y - 62)) < 16) {
					a.dead = true; sfx.pop(); e.st = CHUTE; e.bal = 0; e.vy = -30; burst(e.x, e.y - 62, lin(TIER[e.tier].col), 18);
				}
		}
		arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow &a) { return a.dead; }), arrows.end());
	}
	void upEnemy(Ent &e, float dt)
	{
		e.t += dt;
		const Tier &T = TIER[e.tier];
		e.flapA = std::max(0.f, e.flapA - dt * 4);
		e.sq += (1 - e.sq) * std::min(1.f, dt * 10);
		if (e.st == PUMP) {
			e.vy += 500 * dt; e.vx *= .8f; physics(e, dt); e.timer -= dt; e.pump = clampf(1 - e.timer / e.pmax, 0, 1);
			if (e.y > WATER - 4) { splash(e.x); e.st = GONE; bubbles.push_back({ e.x, WATER - 8, 0 }); return; }   // slipped off an edge
			if (e.timer <= 0) {
				e.st = FLY; e.bal = 1; e.vy = -170; e.flapA = 1;
				if (e.tierFrom != e.tier) {   // finished powering up
					e.tierFrom = e.tier;
					sfx.powerUp();
					burst(e.x, e.y - 20, lin(TIER[e.tier].col), 14);
					addText(e.x, e.y - 70, "Tougher!", TIER[e.tier].col);
				}
			}
		} else if (e.st == FLY) {
			think(e, dt);
			e.cd -= dt;
			// Never fly into the sea on purpose: look half a second ahead and climb early
			const float ahead = e.y + e.vy * .5f + 165 * .125f;
			const bool danger = e.y > WATER - 140 || ahead > WATER - 70;
			if (danger) { e.ty = std::min(e.ty, WATER - 220); e.cd = std::min(e.cd, .12f); }
			bool want = (e.y > std::max(60.f, e.ty) || e.vy > 90 || danger || e.g) && !(e.y < 64 && !e.g);
			if (want && e.cd <= 0) { e.vy = std::max(e.vy - 150, -210.f); e.cd = T.fi * rnd(.7f, 1.3f); e.flapA = 1; e.sq = .85f; }
			float dx = wdx(e.tx - e.x);
			if (fabsf(dx) > 20) { float s = dx > 0 ? 1.f : -1.f; e.vx += s * T.ac * dt; e.face = (int)s; }
			else e.vx *= 1 - 1.5f * dt;
			e.vx = clampf(e.vx, -T.mv, T.mv);
			e.vy = std::min(e.vy + 330 * dt, 200.f);
			// last resort: a flying rival is lifted before it can touch the water
			if (e.y + 12 > WATER - 24 && e.vy > -80) { e.vy = -200; e.flapA = 1; e.sq = .85f; e.cd = T.fi; }
			physics(e, dt);
			if (e.y + 12 > WATER + 6) { splash(e.x); e.st = GONE; bubbles.push_back({ e.x, WATER - 8, 0 }); }
		} else if (e.st == CHUTE) {
			e.vy += (55 - e.vy) * std::min(1.f, dt * 3); e.vx = sinf(e.t * 2.2f) * 35; physics(e, dt);
			if (e.g) { e.st = PUMP; e.tierFrom = e.tier; e.tier = std::min(2, e.tier + 1); e.timer = e.pmax = std::max(2.2f, 4 - e.tier * .6f); e.pump = 0; }
			else if (e.y > WATER - 4) { splash(e.x); e.st = GONE; bubbles.push_back({ e.x, WATER - 8, 0 }); }
		} else if (e.st == FALL) {
			e.vy += 800 * dt; e.x += e.vx * dt; e.y += e.vy * dt; e.rot += dt * 10;
			if (e.y > WATER && !e.spl) { e.spl = true; splash(e.x); }
			if (e.y > H + 40) e.st = GONE;
		}
	}
	void popEnemy(Ent &e, int pid) { sfx.pop(); e.st = CHUTE; e.bal = 0; e.vy = -30; burst(e.x, e.y - 62, lin(TIER[e.tier].col), 18); add(TIER[e.tier].pts[0], e.x, e.y - 78, 0xffffff, pid); }
	void defeat(Ent &e, int pid)
	{
		St was = e.st;
		sfx.kick();
		if (was == PUMP && e.pump > .25f) burst(e.x, e.y - 30, lin(TIER[e.tier].col), 10);
		e.st = FALL; e.vy = -240; float s = wdx(e.x - Pl[pid].x) >= 0 ? 1.f : -1.f; e.vx = s * 120; e.rot = 0;
		e.tierFrom = e.tier;
		add(was == CHUTE ? TIER[e.tier].pts[1] : 750, e.x, e.y - 30, 0xffe27a, pid);
	}
	void combat()
	{
		for (int i = 0; i < 2; i++) {
			if (!flying(i)) continue;
			Ent &p = Pl[i];
			for (auto &e : E) {
				if (!flying(i)) break;
				float dx = wdx(e.x - p.x), dy = e.y - p.y;
				if (e.st == FLY) {
					if (fabsf(dx) < 23 && fabsf(dy - 62) < 26 && p.y < e.y - 4) { popEnemy(e, i); p.vy = -170; }
					else if (p.inv <= 0 && fabsf(dx) < 25 && fabsf(dy + 62) < 27 && e.y < p.y - 4) { e.vy = -150; hurtPlayer(i); break; }
					else if (fabsf(dx) < 22 && fabsf(dy) < 22) { float sg = dx >= 0 ? 1.f : -1.f; p.vx = -sg * 130; e.vx = sg * 130; sfx.bump(); }
				} else if ((e.st == CHUTE || e.st == PUMP) && fabsf(dx) < 24 && fabsf(dy) < 24) defeat(e, i);
			}
		}
		// the two players: bump in co-op; in versus a dragon on top pops the other's balloon
		if (flying(0) && flying(1)) {
			Ent &a = Pl[0], &b = Pl[1];
			const float dx = wdx(b.x - a.x), dy = b.y - a.y;
			auto stomp = [&](int att, int vic, float ddy) {
				Ent &A = Pl[att], &V = Pl[vic];
				if (safe() || V.inv > 0 || fabsf(dx) >= 23 || fabsf(ddy - 62) >= 26 || A.y >= V.y - 4) return false;
				A.vy = -170;
				add(1000, V.x, V.y - 78, balloonCol(att), att);
				hurtPlayer(vic);
				return true;
			};
			bool hit = false;
			if (gameType == VERSUS) hit = stomp(0, 1, dy) || stomp(1, 0, -dy);
			if (!hit && fabsf(dx) < 22 && fabsf(dy) < 22) { float sg = dx >= 0 ? 1.f : -1.f; a.vx = -sg * 130; b.vx = sg * 130; sfx.bump(); }
		}
		for (size_t i = 0; i < E.size(); i++)
			for (size_t j = i + 1; j < E.size(); j++) {
				Ent &a = E[i], &b = E[j];
				if (a.st != FLY || b.st != FLY) continue;
				float dx = wdx(b.x - a.x);
				if (fabsf(dx) < 22 && fabsf(b.y - a.y) < 22) { float sg = dx >= 0 ? 1.f : -1.f; a.vx = -sg * 90; b.vx = sg * 90; }
			}
	}
	std::vector<Ent *> prey()
	{
		std::vector<Ent *> a;
		for (int i = 0; i < 2; i++) if (flying(i) && !safe()) a.push_back(&Pl[i]);
		for (auto &e : E) if (e.st == FLY || e.st == CHUTE) a.push_back(&e);
		return a;
	}
	void upFish(float dt)
	{
		auto c = prey();
		if (!fish.on) {
			Ent *t = nullptr;
			for (auto *e : c) if (e->y + 12 > WATER - 34) { t = e; break; }
			if (t) { fish.watch += dt; if (fish.watch > .55f) { fish.on = true; fish.x = t->x; fish.t = 0; fish.grab = nullptr; fish.watch = 0; } }
			else fish.watch = std::max(0.f, fish.watch - dt);
			return;
		}
		fish.t += dt;
		const float D = 1.25f;
		fish.y = WATER + 30 - sinf(glm::pi<float>() * std::min(1.f, fish.t / D)) * 86;
		if (fish.t < .35f) for (auto *e : c) if (fabsf(wdx(e->x - fish.x)) < 70 && e->y > WATER - 80) { fish.x += clampf(wdx(e->x - fish.x), -200 * dt, 200 * dt); break; }
		if (!fish.grab && fish.t > .3f && fish.t < .85f)
			for (auto *e : c)
				if (fabsf(wdx(e->x - fish.x)) < 20 && fabsf(e->y - (fish.y - 30)) < 26) {
					fish.grab = e;
					if (int pi = playerOf(e); pi >= 0) { sfx.die(); Pl[pi].st = GONE; Pl[pi].timer = 1.5f; shake = 10; }
					else e->st = GONE;
					break;
				}
		if (fish.grab) { fish.grab->x = fish.x; fish.grab->y = fish.y - 30; }
		if (fish.t > D) { fish.on = false; splash(fish.x); fish.grab = nullptr; }
	}
	void upSparks(float dt)
	{
		if (mode == PLAY) {
			sparkT -= dt;
			if (sparkT <= 0) {
				if (sparks.size() < (wave >= 9 ? 4u : 3u) && !clouds.empty()) { auto &c = clouds[(size_t)rnd(0, (float)clouds.size() - .01f)]; if (c.warn <= 0) c.warn = 1.3f; }
				sparkT = std::max(5.f, 15 - wave * 1.2f) * rnd(.7f, 1.3f);
			}
		}
		for (auto &c : clouds)
			if (c.warn > 0) {
				c.warn -= dt;
				if (c.warn <= 0) { float sp = std::min(210.f, 110.f + wave * 7), sx = rnd(0, 1) < .5f ? -1.f : 1.f; sparks.push_back({ c.p.x, c.p.y + 26, sx * sp * .72f, sp * .7f, 14, 0 }); sfx.zap(); }
			}
		for (auto &s : sparks) {
			float ox = s.x, oy = s.y;
			s.t += dt; s.l -= dt; s.x += s.vx * dt; s.y += s.vy * dt;
			if (s.x < 0) s.x += W; else if (s.x >= W) s.x -= W;
			if (s.y < 8) { s.y = 8; s.vy = fabsf(s.vy); }
			if (s.y > WATER - 8) { s.y = WATER - 8; s.vy = -fabsf(s.vy); }
			for (auto &q : PL)
				if (s.x > q.x - 6 && s.x < q.x + q.w + 6 && s.y > q.y - 6 && s.y < q.y + q.h + 6) {
					if (oy <= q.y - 6 || oy >= q.y + q.h + 6) { s.vy = -s.vy; s.y = oy; } else { s.vx = -s.vx; s.x = ox; }
				}
			for (auto &sp : spins) {   // lightning glances off the spinners, at the same speed
				glm::vec2 n, surf, v(s.vx, s.vy);
				float pen;
				if (!touchSpinner(sp, { s.x, s.y }, 6, n, pen, surf)) continue;
				const float in = glm::dot(v, n);
				if (in < 0) { v -= n * (2 * in); s.vx = v.x; s.vy = v.y; sp.hit = std::max(sp.hit, .6f); }
				s.x += n.x * pen; s.y += n.y * pen;
			}
			for (int i = 0; i < 2; i++)
				if (flying(i) && Pl[i].inv <= 0 && fabsf(wdx(s.x - Pl[i].x)) < 16 && fabsf(s.y - Pl[i].y) < 18) { sfx.zap(); burst(Pl[i].x, Pl[i].y - 62, lin(balloonCol(i)), 10); killPlayer(i); }
		}
		sparks.erase(std::remove_if(sparks.begin(), sparks.end(), [](const Spark &s) { return s.l <= 0; }), sparks.end());
	}
	void upBubbles(float dt)
	{
		for (auto &b : bubbles) {
			b.t += dt; b.y -= 46 * dt; b.x += sinf(b.t * 3) * 24 * dt;
			for (int i = 0; i < 2 && !b.dead; i++)
				if (flying(i) && fabsf(wdx(b.x - Pl[i].x)) < 22 && fabsf(b.y - Pl[i].y) < 24) { b.dead = true; sfx.coin(); add(500, b.x, b.y - 10, 0xbff3ff, i); }
			if (b.y < -20) b.dead = true;
		}
		bubbles.erase(std::remove_if(bubbles.begin(), bubbles.end(), [](const Bubble &b) { return b.dead; }), bubbles.end());
	}

	void update(float dt)
	{
		gt += dt;
		for (auto &c : bgClouds) { c.x += .3f * dt; if (c.x > 40) c.x = -40; }
		for (auto &q : parts) {
			q.l -= dt; q.v.y += q.g * dt; q.p += q.v * dt; q.r += q.vr * dt;
			if (q.kind == 1 && q.g == 0) { q.v.x *= .95f; q.s += dt * 8; }
		}
		parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Particle &q) { return q.l <= 0; }), parts.end());
		for (auto &t : texts) t.t += dt;
		texts.erase(std::remove_if(texts.begin(), texts.end(), [](const Text &t) { return t.t >= 1.1f; }), texts.end());
		if (bannerT >= 0) { bannerT += dt; if (bannerT > 2.2f) bannerT = -1; }
		if (overT > 0) overT -= dt;
		if (mode == TITLE || mode == OVER) { flapEdge[0] = flapEdge[1] = false; }
		if (menuMsgT > 0) menuMsgT -= dt;
		if (mode == TITLE) return;
		upSpinners(dt);
		for (int i = 0; i < 2; i++) { upPlayer(i, dt); if (hasP[i]) bounceOff(Pl[i], dt); }
		for (auto &e : E) { upEnemy(e, dt); bounceOff(e, dt); }
		combat();
		upFish(dt);
		upSparks(dt);
		upArrows(dt);
		upBubbles(dt);
		for (int i = 0; i < nPl; i++)
			if (respawnP[i] > 0) { respawnP[i] -= dt; if (respawnP[i] <= 0 && mode != OVER) spawnPlayer(i); }
		bool allGone = !E.empty() && std::all_of(E.begin(), E.end(), [](const Ent &e) { return e.st == GONE; });
		if (mode == PLAY && allGone && !fish.grab) {
			int bonus = 500 * wave;
			for (int i = 0; i < nPl; i++) if (livesP[i] >= 0) scoreP[i] += bonus;
			mode = CLEAR; clearT = 2.6f;
			sparks.clear(); arrows.clear();
			for (auto &c : clouds) c.warn = 0;
			showBanner("Wave clear", "+" + std::to_string(bonus) + " bonus"); sfx.coin();
		}
		if (mode == CLEAR) { clearT -= dt; if (clearT <= 0) startWave(); }
		flapEdge[0] = flapEdge[1] = false;
		shake = std::max(0.f, shake - dt * 30);
		for (int i = 0; i < 2; i++)
			if (rumbleP[i] > 0) { rumbleP[i] -= dt; if (rumbleP[i] <= 0) pad_player_vibrate(i, 0, 0); }
	}

	void tryStart()
	{
		if (menuSel > 0 && !p2Connected) { sfx.nope(); menuMsgT = 3; return; }
		startGame(menuSel == 0 ? SOLO : menuSel == 1 ? COOP : VERSUS);
	}
	void readPad()
	{
		struct pad pads[2];
		pads[0] = ps5_pad();
		const bool has2 = pad_player(1, &pads[1]);
		p2Connected = has2 && (pad_players() & 2u);
		for (int i = 0; i < 2; i++) {
			const struct pad &q = pads[i];
			float sx = q.left_x;
			if (q.held & PAD_LEFT) sx = -1;
			if (q.held & PAD_RIGHT) sx = 1;
			steer[i] = fabsf(sx) < .15f ? 0.f : clampf(sx, -1, 1);
			flapHeld[i] = (q.held & PAD_CROSS) != 0;
		}
		const struct pad &pd = pads[0];
		if (mode == TITLE) {
			// the menu: d-pad or stick up and down, CROSS to start
			const float sy = pd.left_y;
			const bool up = (pd.pressed & PAD_UP) || (sy < -.6f && stickPrevY >= -.6f);
			const bool down = (pd.pressed & PAD_DOWN) || (sy > .6f && stickPrevY <= .6f);
			stickPrevY = sy;
			if (up && menuSel > 0) { menuSel--; sfx.menu(); }
			if (down && menuSel < 2) { menuSel++; sfx.menu(); }
			if (pd.pressed & PAD_CROSS) tryStart();
		} else if (mode == OVER && overT <= 0) {
			if (pd.pressed & PAD_CROSS) startGame(gameType);
			if (pd.pressed & PAD_CIRCLE) { mode = TITLE; E.clear(); hasP[0] = hasP[1] = false; setLevel(0); pal = 0; }
		} else {
			for (int i = 0; i < nPl; i++) {
				const struct pad &q = pads[i];
				if (q.pressed & PAD_CROSS) { if (paused) paused = false; else flapEdge[i] = true; }
				if ((q.pressed & PAD_OPTIONS) && (mode == PLAY || mode == CLEAR)) paused = !paused;
			}
		}
		if (pd.pressed & PAD_SQUARE) { if (rtSupported) rtOn = !rtOn; rtMsgT = 3.f; }
		if (paused && (pd.pressed & PAD_TRIANGLE)) quit = true;
	}

	/* ---------------- drawing ---------------- */
	void bindPrim(bool blend = false)
	{
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, blend ? pBlend : pPrim);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, primLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		VkDeviceSize off = 0;
		vkCmdBindVertexBuffers(cb, 0, 1, &vbuf.buffer, &off);
		vkCmdBindIndexBuffer(cb, ibuf.buffer, 0, VK_INDEX_TYPE_UINT32);
	}
	void prim(const Shape &s, const glm::mat4 &m, glm::vec4 col, glm::vec4 par = glm::vec4(0))
	{
		PC pc{ m, col, par };
		vkCmdPushConstants(cb, primLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PC), &pc);
		vkCmdDrawIndexed(cb, s.count, 1, s.first, 0, 0);
	}
	static glm::mat4 TRS(glm::vec3 t, glm::vec3 s, glm::vec3 eul = glm::vec3(0))
	{
		glm::mat4 m = glm::translate(glm::mat4(1), t);
		if (eul.z != 0) m = glm::rotate(m, eul.z, { 0, 0, 1 });
		if (eul.y != 0) m = glm::rotate(m, eul.y, { 0, 1, 0 });
		if (eul.x != 0) m = glm::rotate(m, eul.x, { 1, 0, 0 });
		return glm::scale(m, s);
	}
	void segment(glm::vec3 a, glm::vec3 b, float r, glm::vec4 col, glm::vec4 par = glm::vec4(0))
	{
		glm::vec3 d = b - a;
		float len = glm::length(d);
		if (len < 1e-5f) return;
		glm::vec3 y = d / len, x = glm::normalize(glm::cross(fabsf(y.y) < .9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0), y)), z = glm::cross(x, y);
		glm::mat4 m(glm::vec4(x * r, 0), glm::vec4(y * len, 0), glm::vec4(z * r, 0), glm::vec4((a + b) * .5f, 1));
		prim(sCyl, m, col, par);
	}
	void puff(glm::vec3 c, float s, glm::vec4 col, glm::vec4 par)
	{
		static const float B[5][4] = { { -1.1f, 0, 0, .8f }, { -.3f, .35f, .1f, 1.05f }, { .6f, .15f, -.1f, .95f }, { 1.35f, -.1f, 0, .65f }, { .2f, -.25f, .3f, .8f } };
		for (auto &b : B) prim(sSphere, TRS(c + glm::vec3(b[0], b[1], b[2]) * s, glm::vec3(b[3], b[3] * .82f, b[3] * .8f) * s), col, par);
	}

	/* The painted panorama stands just past the far edge of the 3D sea (z = -39),
	 * with its painted shoreline row (BACK_SHORE, from the top) on the waterline,
	 * so the 3D sea runs into the painted coast. Wide enough for the camera's drift. */
	static constexpr float BACK_Z = -40.f, BACK_W = 72.f, BACK_SHORE = .72f;
	void drawBackdrop()
	{
		const float H = BACK_W * 768.f / 1344.f;
		PC pc{};
		pc.model = glm::scale(glm::translate(glm::mat4(1), { 0, Y(WATER) + (BACK_SHORE - .5f) * H, BACK_Z }), { BACK_W, H, 1 });
		pc.params = { 0, .35f, 1.05f, 0 }; // y: time-of-day tint, z: brightness
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pBack);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, backLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, backLayout, 1, 1, &backSet, 0, nullptr);
		vkCmdPushConstants(cb, backLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PC), &pc);
		vkCmdDraw(cb, 6, 1, 0, 0);
	}
	/* One static model, lit and fogged like the dragons (skin.frag, no tint) */
	void drawStatic(vkglTF::Model &m, const glm::mat4 &M, glm::vec4 tint = glm::vec4(0))
	{
		if (instCount >= MAX_INST) return;
		InstUBO *u = (InstUBO *)((uint8_t *)instBuf[currentBuffer].mapped + instStride * instCount);
		u->model = M;
		if (glm::determinant(glm::mat3(M)) < 0) tint.z = -1;
		u->tint = tint;   // x: 0 plain, 4 a storm cloud (y glow, w its height), 5 the shark (y mouth open 0-1, w swim phase)
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pMesh);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		uint32_t dyn = (uint32_t)(instStride * instCount);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 1, 1, &instSet[currentBuffer], 1, &dyn);
		VkDeviceSize off = 0;
		vkCmdBindVertexBuffers(cb, 0, 1, &m.vertices.buffer, &off);
		vkCmdBindIndexBuffer(cb, m.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
		for (auto *n : m.linearNodes) {
			if (!n->mesh) continue;
			for (auto *pr : n->mesh->primitives) {
				vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 2, 1, &pr->material.descriptorSet, 0, nullptr);
				vkCmdDrawIndexed(cb, pr->indexCount, 1, pr->firstIndex, 0, 0);
			}
		}
		instCount++;
	}
	/* Model sizes after Blender (work/env_export): each has its walk line (or, for
	 * the castle, the sea line) at y = 0 and is centred in x and z. */
	static constexpr float TOWER_W = 1.508f, TOWER_D = 1.386f, PLAT_W = 1.895f, PLAT_D = 1.68f;
	void drawScenery()
	{
		for (size_t i = 0; i < PL.size(); i++) {
			const Rect &q = PL[i];
			const float top = Y(q.y);
			if (q.ledge) {
				// a tower rising from the sea; its inner wall just past the ledge's edge
				const float tw = 6.f, inner = q.ledge < 0 ? X(q.x + q.w) : X(q.x);
				glm::mat4 M = glm::translate(glm::mat4(1), { q.ledge < 0 ? inner + .1f - tw / 2 : inner - .1f + tw / 2, top, 0 });
				M = glm::scale(M, { (q.ledge < 0 ? 1.f : -1.f) * tw / TOWER_W, 3.5f, 4.2f / TOWER_D });
				drawStatic(envTower, M);
				rtStatics.push_back({ 0, M, 0 });
			} else {
				// the title shows the first meadow everywhere: open grass for the dragons to stand on
				int k = mode == TITLE ? 0 : ISLE_SET[pal & 3][(i + std::max(wave, 1)) % 4];
				if (!isleOk[k]) k = 0;
				const IsleInfo &I = ISLE[k];
				const float w = q.w / SC + .35f;
				const float xs = w / I.W, zs = 2.6f / I.D, ys = clampf(.375f * (xs + zs), 1.25f, 1.9f);
				const bool flip = I.flip && (i % 2) && mode != TITLE;   // vary which corner has the flag, where that is harmless
				glm::mat4 M = glm::translate(glm::mat4(1), { X(q.x + q.w / 2), top, -I.zoff * zs });
				M = glm::rotate(M, flip ? glm::pi<float>() : 0.f, { 0, 1, 0 });
				M = glm::scale(M, { xs, ys, zs });
				drawStatic(isleModel(k), M);
				rtStatics.push_back({ 1, M, k });
			}
		}
		// the castle island, out in the painted sea on the left
		glm::mat4 C = glm::translate(glm::mat4(1), { -11.5f, Y(WATER), -27.f });
		C = glm::rotate(C, .45f, { 0, 1, 0 });
		drawStatic(envCastle, glm::scale(C, glm::vec3(4.3f)));
		rtStatics.push_back({ 2, glm::scale(C, glm::vec3(4.3f)), 0 });
		bindPrim();
	}
	void drawWorld()
	{
		const Palette &p = PAL[pal];
		glm::vec4 rock(lin(p.rock), 1), rock2(lin(p.rock2), 1), grass(lin(p.grass), 1);
		// distant mountains
		static std::vector<glm::vec4> mt;
		if (mt.empty()) {
			std::mt19937 r(7);
			auto f = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(r); };
			for (int i = 0; i < 34; i++) { bool far = i < 18; mt.push_back({ (far ? -90.f : -60.f) + f(0, far ? 180.f : 120.f), far ? 10 + f(0, 12) : 5 + f(0, 6), far ? 9 + f(0, 8) : 6 + f(0, 6), far ? -62 - f(0, 10) : -36 - f(0, 8) }); }
		}
		for (size_t i = 0; i < mt.size() && !hasBackdrop; i++) {
			auto &m = mt[i];
			prim(sCone, TRS({ m.x, Y(WATER) - .6f + m.y / 2, m.w }, { m.z, m.y, m.z * .8f }, { 0, (float)i, 0 }), glm::vec4(lin(i < 18 ? p.m1 : p.m2), 1), { 0, .05f, 0, 0 });
		}
		if (!hasBackdrop) for (auto &c : bgClouds) puff({ c.x, c.y + (-c.z) * .12f, c.z }, c.w, glm::vec4(lin(p.cl) * 1.1f, 1), { 0, 0, 0, 0 });
		// islands and ledges
		if (hasEnv) drawScenery(); // the box versions below are the fallback
		for (size_t i = 0; i < PL.size() && !hasEnv; i++) {
			const Rect &q = PL[i];
			float cx = X(q.x + q.w / 2), top = Y(q.y), w = q.w / SC;
			if (q.ledge) {
				float ext = 4, ww = w + ext, cx2 = cx + q.ledge * ext / 2, hgt = top - (Y(WATER) - 2.5f);
				prim(sBox, TRS({ cx2, top - hgt / 2, 0 }, { ww, hgt, 4.2f }), rock, { 0, .1f, 0, 0 });
				for (int s = 1; s < 4; s++) prim(sBox, TRS({ cx2, top - s * .38f, 2.11f }, { ww * .98f, .06f, .05f }), rock2);
				prim(sBox, TRS({ cx2, top, 0 }, { ww + .12f, .2f, 4.36f }), grass, { 0, .15f, 0, 0 });
			} else {
				float h = q.h / SC;
				prim(sBox, TRS({ cx, top - h / 2, 0 }, { w + .08f, h, 2.5f }), rock, { 0, .1f, 0, 0 });
				float dep = 1.1f + .15f * (float)(i % 3);
				prim(sCone, TRS({ cx, top - h - dep / 2, 0 }, { w / 2, dep, 1.25f }, { glm::pi<float>(), .3f * i, 0 }), rock2, { 0, .05f, 0, 0 });
				prim(sBox, TRS({ cx, top, 0 }, { w + .22f, .2f, 2.68f }), grass, { 0, .15f, 0, 0 });
				for (int k = 0; k < (int)(w * 3); k++) {
					float tx = cx - w / 2 + fmodf(k * 0.618f * w + i, w), tz = fmodf(k * 0.37f, 2.2f) - 1.1f;
					prim(sCone4, TRS({ tx, top + .16f, tz }, { .05f, .14f, .05f }), grass);
				}
			}
		}
		// storm clouds
		for (auto &c : clouds) {
			bool f = c.warn > 0 && ((int)(c.warn * 12) % 2 == 0);
			glm::vec3 pos(X(c.p.x), Y(c.p.y) + sinf(gt * 1.2f + c.p.x) * .06f, 0);
			if (hasAct) {
				// breathes slowly; lights up from inside, flickering, before it lets a spark go
				const int k = (int)(&c - clouds.data());
				const float br = sinf(gt * .9f + c.p.x) * .02f;
				float glow = 0;
				if (c.warn > 0) glow = (.35f + .65f * fabsf(sinf(c.warn * 19) * sinf(c.warn * 7.3f + 1))) * std::min(1.f, (1.35f - c.warn) * 3);
				glm::mat4 M = glm::translate(glm::mat4(1), pos + glm::vec3(0, .1f, 0));
				M = glm::rotate(M, sinf(gt * .5f + k * 2.f) * .1f, { 0, 1, 0 });
				drawStatic(actCloud, glm::scale(M, { (k % 2 ? -1.95f : 1.95f) * (1 + br), 1.5f * (1 - br), 1.6f }), { 4, glow, 0, pos.y });
				bindPrim();
				if (glow > .45f) {
					// short forked bolts under the cloud, a new shape every few frames
					std::mt19937 r((unsigned)(c.warn * 14) * 31 + k);
					auto rf = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(r); };
					for (int n = 0; n < 2; n++) {
						glm::vec3 q = pos + glm::vec3(rf(-1.1f, 1.1f), -.7f, .25f);
						for (int j = 0; j < 4; j++) {
							const glm::vec3 e = q + glm::vec3(rf(-.22f, .22f), -rf(.12f, .24f), 0);
							segment(q, e, .035f - .007f * j, glm::vec4(1, .95f, .62f, 1), { 2, 0, 3.2f, 0 });
							q = e;
						}
					}
				}
				continue;
			}
			puff(pos, .95f, f ? glm::vec4(1, .97f, .75f, 1) : glm::vec4(lin(0x636d93), 1), f ? glm::vec4(2, 0, 1.6f, 0) : glm::vec4(0));
			puff(pos + glm::vec3(.1f, .35f, .3f), .75f, f ? glm::vec4(1, 1, .9f, 1) : glm::vec4(lin(0x8a93b6), 1), f ? glm::vec4(2, 0, 1.4f, 0) : glm::vec4(0));
		}
	}

	/* Glossy pink balls on ivory bars, with gold collars and a gold hub ring */
	void drawShark()
	{
		if (hasAct && fish.on) {
			// nose first out of the water, mouth wide; it snaps shut on its catch and tips over going back in
			const float k = std::min(1.f, fish.t / 1.25f), up = sinf(glm::pi<float>() * k);
			const float sink = 1 - glm::smoothstep(.05f, .5f, up);          // hidden below the surface at both ends
			const float bite = fish.grab ? .12f + .1f * fabsf(sinf(gt * 16)) : std::min(1.f, .25f + fish.t * 3);
			glm::mat4 S = glm::translate(glm::mat4(1), { X(fish.x), Y(fish.y) + .25f - sink * 1.65f, 0 });
			S = glm::rotate(S, (k - .5f) * -.45f, { 0, 0, 1 });
			S = glm::rotate(S, .35f + sinf(fish.t * 5) * .22f, { 0, 1, 0 });
			drawStatic(actShark, glm::scale(S, glm::vec3(1.9f)), { 5, bite, 0, gt * 13 });
			bindPrim();
		}
	}
	void drawSpinners()
	{
		const glm::vec4 gold(lin(0xf2b02e), 1), ivory(lin(0xf6efe0), 1);
		for (auto &s : spins) {
			const float grow = 1 + .14f * s.hit;
			const glm::vec4 pink(glm::mix(lin(0xf0208a), glm::vec3(1, .75f, .85f), .55f * s.hit), 1);
			const glm::mat4 F = glm::rotate(glm::translate(glm::mat4(1), { X(s.p.x), Y(s.p.y), 0 }), -s.a, { 0, 0, 1 });
			const float arm = SPIN_ARM / SC, ball = SPIN_BALL / SC, hub = SPIN_HUB / SC, turn = glm::half_pi<float>();
			if (hasAct) {
				drawStatic(actSpinner, glm::scale(F, glm::vec3(grow)), { 0, .3f * s.hit, 0, 0 });
				bindPrim();
				if (rtSupported && rtOn) for (float o : { -1.f, 1.f }) rtBalls.push_back({ F * TRS({ o * arm, 0, 0 }, glm::vec3(ball * grow)), glm::vec4(lin(0xc4202a), 1) });
				continue;
			}
			prim(sCyl, F * TRS({}, { SPIN_BAR / SC * .7f, 2 * arm, SPIN_BAR / SC * .7f }, { 0, 0, turn }), ivory, { 0, .7f, 0, 0 });
			for (float o : { -1.f, 1.f }) {
				const glm::mat4 B = F * TRS({ o * arm, 0, 0 }, glm::vec3(ball * grow));
				prim(sSphere, B, pink, { 3, .95f, 0, 0 });
				if (rtSupported && rtOn) rtBalls.push_back({ B, pink });
				// collar where the bar meets the ball, and a band half way along
				prim(sTorus, F * TRS({ o * (arm - ball * .92f), 0, 0 }, glm::vec3(ball * .42f), { 0, turn, 0 }), gold, { 0, .9f, 0, 0 });
				prim(sTorus, F * TRS({ o * (hub + .06f), 0, 0 }, glm::vec3(ball * .34f), { 0, turn, 0 }), gold, { 0, .9f, 0, 0 });
			}
			prim(sTorus, F * TRS({}, glm::vec3(hub * .85f)), gold, { 0, .9f, 0, 0 });
			prim(sSphere, F * TRS({}, { hub * .62f, hub * .62f, hub * .8f }), pink, { 3, .95f, 0, 0 });
		}
	}

	void drawArrows()
	{
		const glm::vec4 wood(lin(0x9a6a3c), 1), steel(lin(0xd5dbe6), 1), red(lin(0xe5383b), 1);
		for (auto &a : arrows) {
			if (a.warn > 0) continue;   // still only the warning (drawn with the HUD)
			const float d = a.vx > 0 ? 1.f : -1.f;
			// brought toward the camera along its line of sight: same place on screen, but in front of the clouds
			const glm::vec3 eye(sceneData.camPos), at = eye + (glm::vec3(X(a.x), Y(a.y), 0) - eye) * .93f;
			const glm::mat4 F = glm::scale(glm::translate(glm::mat4(1), at), { d * .93f, .93f, .93f });
			prim(sCyl, F * TRS({}, { .045f, 1.3f, .045f }, { 0, 0, glm::half_pi<float>() }), wood, { 0, .3f, 0, 0 });
			prim(sCone, F * TRS({ .78f, 0, 0 }, { .13f, .34f, .09f }, { 0, 0, -glm::half_pi<float>() }), steel, { 0, .9f, 0, 0 });
			for (int k = 0; k < 3; k++)
				prim(sBox, F * glm::rotate(glm::mat4(1), k * 2.0944f + gt * 6, glm::vec3(1, 0, 0)) * TRS({ -.55f, .1f, 0 }, { .3f, .17f, .02f }, { 0, 0, -.25f }), red, { 0, .2f, 0, 0 });
		}
	}

	struct Pose { glm::mat4 world; glm::vec3 hand; glm::mat4 rootM; };
	Pose poseDragon(Dragon &d, Ent &e, float xpx, float dt, int tierTint, bool ghostCopy)
	{
		const float t = e.t;
		const bool dead = e.st == DEAD || e.st == FALL, fly = e.st == FLY && !dead, ch = e.st == CHUTE, pump = e.st == PUMP;
		if (!ghostCopy) { float tgt = e.face > 0 ? .75f : -.75f; e.yaw += (tgt - e.yaw) * std::min(1.f, dt * 9); }
		const bool walking = e.g && fabsf(e.vx) > 10 && !pump;
		d.resetPose();
		const glm::vec3 AX(1, 0, 0), AY(0, 1, 0), AZ(0, 0, 1);
		const bool animated = d.hasClip(C_IDLE) && d.hasClip(C_FLY) && d.hasClip(C_TUMBLE);
		if (animated) {
			// which clip this state wants, and how fast it should run
			int want = C_FLY;
			float rate = 1;
			if (dead) want = C_TUMBLE;
			else if (ch) want = C_CHUTE;
			else if (pump) want = C_PUMP;
			else if (e.g && e.player && (mode == CLEAR || (mode == TITLE && fmodf(e.t + e.pid * 1.3f, 6.f) < 1.6f))) want = C_CHEER;
			else if (walking) { want = C_WALK; rate = clampf(fabsf(e.vx) / 110.f, .6f, 1.8f); }
			else if (e.g) want = C_IDLE;
			if (!d.hasClip(want)) want = e.g ? C_IDLE : C_FLY;
			if (!ghostCopy) {
				if (want != e.clip) {
					e.pclip = e.clip; e.pct = e.ct; e.clip = want; e.ct = 0;
					e.fade = e.pclip < 0 ? 1 : 0;
				}
				e.ct += dt * rate; e.pct += dt;
				e.fade = std::min(1.f, e.fade + dt / .16f);
				// a new flap (flapA jumps back up to 1) starts the flap layer
				if (e.flapA > e.lastFlapA + .3f && fly) e.flapT = 0;
				e.lastFlapA = e.flapA;
				e.flapT += dt;
			}
			const size_t nb = d.animBones.size();
			AnimPose P, Q;
			d.sample(e.clip >= 0 ? e.clip : want, e.clip >= 0 ? e.ct : 0, P);
			if (e.fade < 1 && e.pclip >= 0) {
				d.sample(e.pclip, e.pct, Q);
				Dragon::blend(Q, P, e.fade * e.fade * (3 - 2 * e.fade), nb);
				P = Q;
			}
			if (fly && d.hasClip(C_FLAP)) {
				const float fd = d.clips[d.clipIndex[C_FLAP]].dur;
				if (e.flapT < fd) {
					const float w = std::min(1.f, e.flapT / .04f) * std::min(1.f, (fd - e.flapT) / .08f);
					d.sample(C_FLAP, e.flapT, Q);
					Dragon::blend(P, Q, w, nb);
				}
			}
			d.apply(P);
			// small live touches on top: look up or down with the climb, glance around
			if (fly) d.rot("head", AX, clampf(-e.vy / 1200, -.15f, .1f));
		} else {
			d.rot("head", AX, dead ? 0 : clampf(-e.vy / 900, -.2f, .15f)); d.rot("head", AZ, sinf(t * 1.7f) * .06f);
			d.rot("spine", AZ, walking ? sinf(t * 16) * .05f : 0); d.rot("chest", AX, pump ? .12f : 0);
			float lw = walking ? sinf(t * 16) * .6f : e.g ? 0 : sinf(t * 5) * .22f + .18f;
			d.rot("legL", AX, lw); d.rot("legR", AX, e.g ? -lw : -lw * .6f + .32f);
			d.rot("footL", AX, e.g ? 0 : -.25f); d.rot("footR", AX, e.g ? 0 : -.25f);
			if (dead) { d.rot("armL", AZ, -2.3f + sinf(t * 20) * .5f); d.rot("armR", AZ, 2.3f + sinf(t * 20 + 1) * .5f); }
			else if (ch) { d.rot("armL", AZ, -2.5f); d.rot("armR", AZ, 2.5f); }
			else if (pump) { float a = -(1.1f + sinf(t * 14) * .4f); d.rot("armL", AX, a); d.rot("armL", AZ, .25f); d.rot("armR", AX, a); d.rot("armR", AZ, -.25f); }
			else { d.rot("armL", AZ, -(.25f + (e.g ? 0 : sinf(t * 7) * .15f))); d.rot("armR", AZ, e.bal > 0 ? 2.3f : .25f); }
			d.rot("foreR", AZ, fly && e.bal > 0 ? .35f : 0);
			float a = dead ? sinf(t * 20) * .6f : ch ? -.35f : fly ? .12f + e.flapA * .8f + sinf(t * (e.g ? 3 : 11)) * (e.g ? .05f : .22f) : .05f;
			d.rot("wingR", AZ, a); d.rot("wingL", AZ, -a); d.rot("wingR2", AZ, a * .45f); d.rot("wingL2", AZ, -a * .45f);
			float sp = walking ? 9.f : 2.4f;
			d.rot("tail1", AY, sinf(t * sp) * .3f); d.rot("tail2", AY, sinf(t * sp - .7f) * .35f); d.rot("tail3", AX, sinf(t * sp - 1.4f) * .25f);

		}
		Pose out;
		const float sq = pump ? 1 + sinf(t * 14) * .05f : e.sq;
		glm::mat4 root = glm::translate(glm::mat4(1), { X(xpx), Y(e.y), 0 });
		if (dead) root = glm::rotate(root, -e.rot, { 0, 0, 1 });
		out.rootM = root;
		glm::mat4 body = glm::rotate(root, e.yaw, { 0, 1, 0 });
		body = glm::rotate(body, dead ? 0 : clampf(e.vx / 700, -.22f, .22f) * -1.f, { 0, 0, 1 });
		body = glm::translate(body, { 0, pump ? fabsf(sinf(t * 14)) * .02f : 0, 0 });
		body = glm::scale(body, { 1 / sqrtf(sq), sq, 1 / sqrtf(sq) });
		out.world = glm::scale(glm::translate(body, { 0, -.3f, 0 }), glm::vec3(DS));
		// joint matrices into this instance's slot
		InstUBO *u = (InstUBO *)((uint8_t *)instBuf[currentBuffer].mapped + instStride * instCount);
		u->model = out.world;
		d.joints(u->joints);
		const bool blink = e.player && e.inv > 0 && ((int)(e.inv * 14) % 2 == 1);
		float from = (float)tierTint, w = 1, glow = 0;
		if (!e.player && e.st == PUMP && e.tierFrom != e.tier) {
			from = (float)e.tierFrom;
			w = glm::smoothstep(.12f, .95f, e.pump);
			glow = .18f * (.5f + .5f * sinf(e.t * 14)) * (1 - fabsf(w * 2 - 1));
		}
		u->tint = glm::vec4((float)tierTint, (blink ? .35f : 0.f) + glow, from, w);
		out.hand = glm::vec3(out.world * glm::vec4(d.boneTip("handR", .06f), 1));
		return out;
	}
	void drawDragon(Dragon &d)
	{
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pSkin);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		uint32_t dyn = (uint32_t)(instStride * instCount);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 1, 1, &instSet[currentBuffer], 1, &dyn);
		VkDeviceSize off = 0;
		vkCmdBindVertexBuffers(cb, 0, 1, &d.model.vertices.buffer, &off);
		vkCmdBindIndexBuffer(cb, d.model.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
		for (auto *n : d.model.linearNodes) {
			if (!n->mesh) continue;
			for (auto *pr : n->mesh->primitives) {
				vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, skinLayout, 2, 1, &pr->material.descriptorSet, 0, nullptr);
				vkCmdDrawIndexed(cb, pr->indexCount, 1, pr->firstIndex, 0, 0);
			}
		}
		instCount++;
	}
	/* One dragon with its balloons, strings, parachute and pump balloon */
	void drawCharacter(Ent &e, float xpx, float dt, bool ghostCopy)
	{
		if (instCount >= MAX_INST) return;
		Dragon &d = e.player ? pip : thorn;
		int tint = e.player ? (e.pid == 1 ? 3 : 0) : e.tier;
		bool blinkHide = false;
		(void)blinkHide;
		Pose ps = poseDragon(d, e, xpx, dt, tint, ghostCopy);
		if (rtSupported && rtOn) rtDragons.push_back({ &d, instCount, ps.world, tint });   // tint 3: player 2
		drawDragon(d);
		bindPrim();
		const bool dead = e.st == DEAD || e.st == FALL;
		const glm::vec4 bc = glm::vec4(lin(e.player ? balloonCol(e.pid) : TIER[e.tier].col), 1);
		const int n = (e.st == FLY && !dead) ? e.bal : 0;
		const float bob = sinf(e.t * 3) * .05f, sway = -e.vx * .0012f;
		const float offs[2][3] = { { -.32f, 1.55f + bob, .16f }, { .3f, 1.65f - bob, -.16f } };
		for (int i = 0; i < n; i++) {
			const float one[3] = { 0, 1.6f + bob, 0 };
			const float *o = n == 1 ? one : offs[i];
			glm::vec3 bp = glm::vec3(ps.rootM * glm::vec4(o[0] + sway * 1.5f, o[1], o[2], 1));
			const glm::mat4 BM = TRS(bp, glm::vec3(.29f, .33f, .29f), { 0, 0, clampf(e.vx * .0015f, -.3f, .3f) });
			prim(sSphere, BM, bc, { 3, .9f, 0, 0 });
			if (rtSupported && rtOn) rtBalls.push_back({ BM, bc });
			prim(sCone, TRS(bp - glm::vec3(0, .35f, 0), glm::vec3(.04f, .06f, .04f), { glm::pi<float>(), 0, 0 }), bc, { 0, .6f, 0, 0 });
			glm::vec3 a = ps.hand, b = bp - glm::vec3(0, .37f, 0), c = (a + b) * .5f + glm::vec3(sway * 2 + sinf(e.t * 4 + i) * .03f, 0, 0);
			glm::vec3 prev = a;
			for (int k = 1; k <= 6; k++) {
				float u = k / 6.f, iu = 1 - u;
				glm::vec3 q = iu * iu * a + 2 * iu * u * c + u * u * b;
				segment(prev, q, .006f, glm::vec4(1, 1, 1, 1), { 2, 0, .9f, 0 });
				prev = q;
			}
		}
		if (e.st == CHUTE) {
			glm::vec3 cp = glm::vec3(ps.rootM * glm::vec4(0, 1.55f, 0, 1));
			prim(sDome, TRS(cp, { .62f, .4f, .62f }, { 0, gt * .6f, sinf(e.t * 2.2f) * .15f }), glm::vec4(lin(TIER[e.tier].col), 1), { 0, .3f, 0, 0 });
			for (int k = 0; k < 4; k++) {
				float ang = k * 1.5708f + gt * .6f;
				segment(cp + glm::vec3(cosf(ang) * .58f, 0, sinf(ang) * .58f), glm::vec3(ps.rootM * glm::vec4(0, .4f, 0, 1)), .005f, glm::vec4(1), { 2, 0, .9f, 0 });
			}
		}
		if (e.st == PUMP && e.pump > .05f) {
			float s = .25f + e.pump * .8f;
			glm::vec3 pp = glm::vec3(ps.rootM * glm::vec4(0, 1.1f + s * .35f, .05f, 1));
			prim(sSphere, TRS(pp, glm::vec3(.29f, .33f, .29f) * s), bc, { 3, .9f, 0, 0 });
		}
	}

	void drawEffects()
	{
		const Palette &p = PAL[pal];
		// fish: drawn here only when its model is missing (see drawShark)
		if (fish.on && !hasAct) {
			float open = fish.t > .25f && !fish.grab ? std::min(1.f, (fish.t - .25f) * 5) : .2f;
			glm::vec3 c(X(fish.x), Y(fish.y) - .1f, 0);
			glm::mat4 F = glm::rotate(glm::translate(glm::mat4(1), c), sinf(fish.t * 3) * .12f, { 0, 0, 1 });
			glm::vec4 teal(lin(0x3d9a8f), 1);
			prim(sSphere, F * TRS({}, { .48f, .86f, .42f }), teal, { 0, .5f, 0, 0 });
			prim(sSphere, F * TRS({ 0, -.12f, .18f }, { .3f, .6f, .28f }), glm::vec4(lin(0xc6f5e3), 1), { 0, .3f, 0, 0 });
			prim(sSphere, F * TRS({ 0, .72f, .05f }, { .12f + .2f * open, .08f + .06f * open, .1f + .18f * open }), glm::vec4(lin(0x14302e), 1));
			for (int s : { -1, 1 }) {
				prim(sSphere, F * TRS({ s * .27f, .36f, .26f }, { .11f, .11f, .08f }), glm::vec4(1), { 0, .8f, 0, 0 });
				prim(sSphere, F * TRS({ s * .29f, .36f, .33f }, { .055f, .06f, .05f }), glm::vec4(.02f, .02f, .03f, 1), { 0, .9f, 0, 0 });
				prim(sCone, F * TRS({ s * .48f, -.2f, 0 }, { .18f, .42f, .08f }, { 0, 0, s * 1.9f }), teal);
			}
			prim(sCone, F * TRS({ 0, -1, 0 }, { .3f, .5f, .1f }, { 0, 0, sinf(gt * 14) * .3f }), teal);
		}
		// sparks
		for (auto &s : sparks) {
			float k = std::min(1.f, s.l), pul = 1 + sinf(s.t * 30) * .15f;
			prim(sSphere, TRS({ X(s.x), Y(s.y), .1f }, glm::vec3(.12f * pul)), glm::vec4(1, 1, .85f, 1), { 2, 0, 3.5f * k, 0 });
			for (int r = 0; r < 4; r++) {
				float an = s.t * 9 + r * 1.5708f;
				glm::vec3 c(X(s.x), Y(s.y), .1f);
				segment(c, c + glm::vec3(cosf(an), sinf(an), 0) * .32f * pul, .015f, glm::vec4(1, .95f, .5f, 1), { 2, 0, 3 * k, 0 });
			}
		}
		// particles
		for (auto &q : parts) {
			float a = clampf(q.l / q.m, 0, 1);
			glm::vec3 pos(X(q.p.x), Y(q.p.y), q.p.z / SC);
			if (q.kind == 0) prim(sBox, TRS(pos, glm::vec3(q.s / SC * 1.6f, q.s / SC, q.s / SC * .4f), { q.r, q.r * .7f, q.r * 1.3f }), glm::vec4(q.c, 1), { 0, .4f, 0, 0 });
			else prim(sSphere, TRS(pos, glm::vec3(q.s / SC * (q.g == 0 ? a : 1))), glm::vec4(q.c, 1), { 0, .3f, 0, 0 });
		}
		// the sea
		if (pWater) drawSea();
		else if (hasBackdrop) prim(sGrid, TRS({ 0, Y(WATER), -16 }, { 110, 1, 46 }), glm::vec4(lin(0x5b8ba3), 1), { 1, 0, 0, 1 });
		else prim(sGrid, TRS({ 0, Y(WATER), -16 }, { 110, 1, 46 }), glm::vec4(glm::mix(lin(p.w1), lin(0x1f86d0), .62f), 1), { 1, 0, 0, 0 });
		// see-through things last
		bindPrim(true);
		for (auto &b : bubbles) {
			float s = 1 + sinf(b.t * 6) * .06f;
			prim(sSphere, TRS({ X(b.x), Y(b.y), 0 }, glm::vec3(.3f * s, .3f / s, .3f * s)), glm::vec4(lin(0xdff7ff), .35f), { 0, .95f, 0, 0 });
		}
		for (auto &s : sparks) prim(sSphere, TRS({ X(s.x), Y(s.y), .1f }, glm::vec3(.45f)), glm::vec4(1, .85f, .3f, .3f * std::min(1.f, s.l)), { 2, 0, 2, 0 });
	}

	void updateScene()
	{
		const Palette &p = PAL[pal];
		float px = 0, py = 0;
		int nf = 0;
		for (int i = 0; i < 2; i++) if (flying(i)) { px += Pl[i].x; py += Pl[i].y; nf++; }
		if (nf) { px /= nf; py /= nf; } else { px = W / 2; py = H / 2; }
		camX += (clampf(X(px) * .06f, -.7f, .7f) - camX) * std::min(1.f, frameTimer * 1.5f);
		camY += (clampf(Y(py) * .05f, -.4f, .4f) - camY) * std::min(1.f, frameTimer * 1.5f);
		float sh = shake / SC * .6f;
		glm::vec3 eye(camX + rnd(-sh, sh + 1e-6f), 1.6f + camY + rnd(-sh, sh + 1e-6f), 25.6f), at(camX * .4f, .15f + camY * .4f, 0);
		if (mode == TITLE) {   // close on the dragons on the middle island, drifting slowly
			const float gy = Y(300);
			at = glm::vec3(sinf(gt * .23f) * .25f, gy + 1.15f, 0);
			eye = glm::vec3(sinf(gt * .23f) * 1.6f, gy + 1.9f, 9.5f);
		}
		sceneData.view = glm::lookAt(eye, at, { 0, 1, 0 });
		sceneData.proj = glm::perspective(glm::radians(30.f), (float)width / (float)height, .1f, 220.f);
		sceneData.proj[1][1] *= -1;
		sceneData.lightDir = glm::vec4(glm::normalize(glm::vec3(p.sx > 0 ? 8 : -8, 15, 13)), 0);
		sceneData.camPos = glm::vec4(eye, 1);
		sceneData.skyTop = glm::vec4(lin(p.top), 1);
		sceneData.skyBot = glm::vec4(lin(p.bot), 1);
		sceneData.ground = glm::vec4(lin(p.w1) * .6f, 1);
		sceneData.sunCol = glm::vec4(lin(p.sun) * p.li * .55f, p.hi * 1.4f);
		sceneData.fogCol = glm::vec4(lin(p.fog), .55f);
		const VkFormat f = swapChain.colorFormat;
		const bool srgb = f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_R8G8B8A8_SRGB || f == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
		sceneData.misc = glm::vec4(gt, 48, 150, srgb ? 0.f : 1.f);
		sceneData.sunScreen = glm::vec4(p.sx, -p.sy, .5f, 0);
		memcpy(sceneBuf[currentBuffer].mapped, &sceneData, sizeof(sceneData));
	}

	void buildCommandBuffer(float dt)
	{
		cb = drawCmdBuffers[currentBuffer];
		instCount = 0;
		rtDragons.clear(); rtStatics.clear(); rtBalls.clear();
		VkCommandBufferBeginInfo bi = vks::initializers::commandBufferBeginInfo();
		VK_CHECK_RESULT(vkBeginCommandBuffer(cb, &bi));
		beginDynamicRendering(cb);
		VkViewport vp = vks::initializers::viewport((float)width, (float)height, 0.0f, 1.0f);
		vkCmdSetViewport(cb, 0, 1, &vp);
		VkRect2D sc = vks::initializers::rect2D(width, height, 0, 0);
		vkCmdSetScissor(cb, 0, 1, &sc);
		// sky
		vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pSky);
		vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, primLayout, 0, 1, &sceneSet[currentBuffer], 0, nullptr);
		vkCmdDraw(cb, 3, 1, 0, 0);
		if (hasBackdrop) drawBackdrop();
		bindPrim();
		drawWorld();
		drawShark();
		drawSpinners();
		drawArrows();
		// dragons (with copies at the screen's edges while they wrap round)
		auto drawWith = [&](Ent &e) {
			bool show = e.st != GONE || fish.grab == &e;
			if (!show) return;
			drawCharacter(e, e.x, dt, false);
			if (fish.grab != &e) {
				if (e.x < 70) drawCharacter(e, e.x + W, 0, true);
				else if (e.x > W - 70) drawCharacter(e, e.x - W, 0, true);
			}
		};
		if (mode == TITLE) {
			// Pip (and, for the two-player choices, blue Pip) facing a Thornback pumping up a balloon
			static Ent showP = mk(420, 288, true), showP2 = mk(470, 288, true), showB = mk(545, 288, false);
			const bool two = menuSel > 0;
			showP.x += ((two ? 392.f : 425.f) - showP.x) * std::min(1.f, dt * 6);
			for (Ent *e : { &showP, &showP2, &showB }) { e->t += dt; e->g = true; e->vx = 0; }
			showP.face = 1; showP.bal = 2;
			showP2.pid = 1; showP2.face = 1; showP2.bal = 2; showP2.yaw = .75f;
			showB.face = -1; showB.tier = showB.tierFrom = 0; showB.st = PUMP; showB.bal = 0;
			showB.pump = fmodf(showB.t * .3f, 1.f);
			drawWith(showP);
			if (two) drawWith(showP2);
			drawWith(showB);
		} else {
			for (int i = 0; i < 2; i++) if (hasP[i]) drawWith(Pl[i]);
			for (auto &e : E) drawWith(e);
		}
		if (pWater && rtOn) {
			// a break in the drawing: everything the sea reflects is posed and drawn; build what the rays need
			vkCmdEndRendering(cb);
			recordRayTracingPrep();
			resumeRendering();
		}
		bindPrim();
		drawEffects();
		drawUI(cb);
		endDynamicRendering(cb);
		VK_CHECK_RESULT(vkEndCommandBuffer(cb));
	}

	void render() override
	{
		if (!prepared) return;
		VulkanExampleBase::prepareFrame();
		readPad();
		float dt = std::min(frameTimer, .1f);
		if (!paused) {
			acc += dt;
			while (acc >= 1 / 60.f) { update(1 / 60.f); acc -= 1 / 60.f; }
		}
		sfx.music(mode == TITLE ? 1 : (mode == PLAY || mode == CLEAR) ? 2 : 0);
		sfx.musicLevel(paused ? .35f : 1.f);
		updateScene();
		if (frameTimer > 0) fpsAvg += (1.f / frameTimer - fpsAvg) * .05f;
		rtMsgT = std::max(0.f, rtMsgT - frameTimer);
		buildCommandBuffer(paused ? 0.f : dt);
		VulkanExampleBase::submitFrame();
	}

	/* ---------------- HUD ---------------- */
	glm::vec2 toScreen(float x, float y)
	{
		glm::vec4 c = sceneData.proj * sceneData.view * glm::vec4(X(x), Y(y), 0, 1);
		return { (c.x / c.w * .5f + .5f) * width, (c.y / c.w * .5f + .5f) * height };
	}
	void text(ImDrawList *dl, float size, glm::vec2 pos, uint32_t rgb, const std::string &s, float align = 0, float alpha = 1)
	{
		ImFont *font = size > height * .037f ? fontMid : fontSmall;
		if (!font) font = ImGui::GetFont();
		ImVec2 ext = font->CalcTextSizeA(size, FLT_MAX, 0, s.c_str());
		ImVec2 at(pos.x - ext.x * align, pos.y);
		const ImU32 shadow = IM_COL32(10, 16, 48, (int)(200 * alpha));
		const ImU32 col = IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, (int)(255 * alpha));
		for (float o : { -1.f, 1.f }) {
			dl->AddText(font, size, ImVec2(at.x + o * size * .05f, at.y + size * .06f), shadow, s.c_str());
			dl->AddText(font, size, ImVec2(at.x, at.y + o * size * .05f + size * .03f), shadow, s.c_str());
		}
		dl->AddText(font, size, at, col, s.c_str());
	}
	/* A heading: chunky letters, light at the top and deeper at the foot, in a dark
	 * outline with a drop shadow */
	void heading(ImDrawList *dl, float size, glm::vec2 pos, uint32_t top, uint32_t foot, const std::string &s, float alpha = 1)
	{
		ImFont *font = fontBig ? fontBig : fontMid ? fontMid : ImGui::GetFont();
		const ImVec2 ext = font->CalcTextSizeA(size, FLT_MAX, 0, s.c_str());
		const ImVec2 at(floorf(pos.x - ext.x * .5f), floorf(pos.y));
		const float r = size * .045f;
		// fading, the overlapping outline copies add up: weaken each one so the whole fades evenly
		const int oa = (int)(255 * (alpha >= 1 ? 1.f : alpha * alpha * alpha));
		dl->AddText(font, size, ImVec2(at.x, at.y + size * .085f), IM_COL32(8, 10, 34, (int)(150 * alpha)), s.c_str());
		for (int i = 0; i < 16; i++) {
			const float a = i * glm::two_pi<float>() / 16;
			dl->AddText(font, size, ImVec2(at.x + cosf(a) * r, at.y + sinf(a) * r), IM_COL32(38, 22, 64, oa), s.c_str());
		}
		const int v0 = dl->VtxBuffer.Size;
		dl->AddText(font, size, at, IM_COL32_WHITE, s.c_str());
		for (int i = v0; i < dl->VtxBuffer.Size; i++) {
			ImDrawVert &v = dl->VtxBuffer[i];
			const float k = clampf((v.pos.y - at.y) / size * 1.5f - .3f, 0, 1);
			auto ch = [&](int sh) { return (int)(((top >> sh) & 255) * (1 - k) + ((foot >> sh) & 255) * k + .5f); };
			v.col = IM_COL32(ch(16), ch(8), ch(0), (int)(255 * alpha));
		}
	}
	void OnUpdateUIOverlay(vks::UIOverlay *) override
	{
		ImDrawList *dl = ImGui::GetOverlayDrawList();
		if (rtMsgT > 0) {
			char m[96];
			if (!rtSupported) snprintf(m, sizeof m, "Ray-traced reflections: not available on this driver");
			else snprintf(m, sizeof m, "Ray-traced reflections: %s   %.0f fps", rtOn ? "ON" : "OFF", fpsAvg);
			text(dl, height * .032f, { width * .5f, height * .9f }, 0xffffff, m, .5f, std::min(1.f, rtMsgT));
		}
		const float u = height / 1080.f;
		auto balloons = [&](float x, float y, int n, uint32_t col, float dir) {
			for (int i = 0; i < std::max(0, n); i++) {
				ImVec2 c(x + dir * i * 40 * u, y);
				dl->AddCircleFilled(c, 14 * u, IM_COL32((col >> 16) & 255, (col >> 8) & 255, col & 255, 255));
				dl->AddCircleFilled(ImVec2(c.x - 4 * u, c.y - 5 * u), 4 * u, IM_COL32(255, 255, 255, 170));
			}
		};
		if (mode != TITLE) {
			text(dl, 52 * u, { 46 * u, 30 * u }, 0xffffff, (nPl > 1 ? "P1  " : "") + std::to_string(scoreP[0]));
			balloons(62 * u, 118 * u, livesP[0], balloonCol(0), 1);
			text(dl, 44 * u, { width * .5f, 30 * u }, 0xffffff, "Wave " + std::to_string(wave), .5f);
			if (nPl > 1) {
				text(dl, 52 * u, { width - 46 * u, 30 * u }, 0xffffff, "P2  " + std::to_string(scoreP[1]), 1);
				balloons(width - 62 * u, 118 * u, livesP[1], balloonCol(1), -1);
				text(dl, 34 * u, { width * .5f, 84 * u }, 0xffe27a, "Best " + std::to_string(std::max(best, std::max(scoreP[0], scoreP[1]))), .5f);
			} else {
				text(dl, 40 * u, { width - 46 * u, 32 * u }, 0xffe27a, "Best " + std::to_string(std::max(best, scoreP[0])), 1);
			}
		}
		for (auto &t : texts) {
			glm::vec2 s = toScreen(t.x, t.y - t.t * 40);
			text(dl, 36 * u, s, t.col, t.s, .5f, 1 - t.t / 1.1f);
		}
		for (auto &w : arrows)   // an arrow is about to come from this side, at this height
			if (w.warn > 0 && (int)(w.warn * 10) % 2 == 0) {
				const bool left = w.vx > 0;
				const float y = toScreen(W / 2, w.y).y, x = left ? 70 * u : width - 70 * u, d = left ? 1.f : -1.f;
				dl->AddTriangleFilled(ImVec2(x + d * 46 * u, y), ImVec2(x - d * 26 * u, y - 36 * u), ImVec2(x - d * 26 * u, y + 36 * u), IM_COL32(255, 70, 60, 235));
				text(dl, 60 * u, { x + d * 84 * u, y - 32 * u }, 0xff5a4a, "!", .5f);
			}
		if (bannerT >= 0) {
			float a = bannerT < .3f ? bannerT / .3f : bannerT > 1.8f ? (2.2f - bannerT) / .4f : 1;
			heading(dl, 120 * u, { width * .5f, height * .355f }, 0xffffff, 0xbfd4ff, banner1, clampf(a, 0, 1));
			if (!banner2.empty()) text(dl, 54 * u, { width * .5f, height * .36f + 125 * u }, 0xffe27a, banner2, .5f, clampf(a, 0, 1));
		}
		auto panel = [&](const std::string &h, const std::string &l1, const std::string &l2) {
			dl->AddRectFilled(ImVec2(0, 0), ImVec2((float)width, (float)height), IM_COL32(11, 16, 48, 120));
			heading(dl, 150 * u, { width * .5f, height * .245f }, 0xffffff, 0xbfd4ff, h);
			text(dl, 46 * u, { width * .5f, height * .26f + 170 * u }, 0xffffff, l1, .5f);
			text(dl, 46 * u, { width * .5f, height * .26f + 235 * u }, 0xffe27a, l2, .5f);
		};
		if (mode == TITLE) {
			// a light wash at the top and bottom only, so the dragons stay bright
			dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2((float)width, height * .34f), IM_COL32(11, 16, 48, 150), IM_COL32(11, 16, 48, 150), IM_COL32(11, 16, 48, 0), IM_COL32(11, 16, 48, 0));
			dl->AddRectFilledMultiColor(ImVec2(0, height * .64f), ImVec2((float)width, (float)height), IM_COL32(11, 16, 48, 0), IM_COL32(11, 16, 48, 0), IM_COL32(11, 16, 48, 170), IM_COL32(11, 16, 48, 170));
			const float bob = sinf(gt * 1.4f) * 6 * u;
			heading(dl, 175 * u, { width * .5f, height * .05f + bob }, 0xfff3a0, 0xff9a2e, "DragonFight");
			text(dl, 40 * u, { width * .5f, height * .07f + 175 * u }, 0xffffff, "Climb above a rival, drop onto its balloon, then bump it off its parachute.", .5f);
			const char *items[3] = { "1 Player", "2 Players  -  Co-op", "2 Players  -  Versus" };
			for (int i = 0; i < 3; i++) {
				const bool sel = i == menuSel, needs2 = i > 0 && !p2Connected;
				const uint32_t col = sel ? 0xffe27a : needs2 ? 0x9aa3c0 : 0xffffff;
				const float y = height * .70f + i * 62 * u;
				text(dl, (sel ? 56 : 48) * u, { width * .5f, y }, col, sel ? std::string("> ") + items[i] + " <" : items[i], .5f);
			}
			std::string hint = menuSel == 0 ? "Stick to steer, CROSS to flap.  Rivals that land safely power up: pink, then teal, then gold."
				: menuSel == 1 ? "Two dragons against the rivals.  You can bump each other but not pop."
				: "Against each other as well: drop onto the other dragon's balloon for 1000.";
			text(dl, 34 * u, { width * .5f, height * .70f + 200 * u }, 0xc9d4ff, hint, .5f);
			const std::string p2 = p2Connected ? "Player 2 controller: ready" : "Player 2: sign in a second user on another controller";
			text(dl, 32 * u, { width * .5f, height * .70f + 250 * u }, p2Connected ? 0x8ff0b0 : (menuMsgT > 0 ? 0xff8a8a : 0x9aa3c0), p2, .5f);
		} else if (mode == OVER && overT <= 0) {
			std::string l1;
			if (nPl == 1) l1 = "Wave " + std::to_string(wave) + "  -  " + std::to_string(scoreP[0]) + " points  -  best " + std::to_string(best);
			else {
				l1 = "Wave " + std::to_string(wave) + "  -  P1 " + std::to_string(scoreP[0]) + "   P2 " + std::to_string(scoreP[1]);
				if (gameType == VERSUS) l1 += scoreP[0] == scoreP[1] ? "  -  a draw!" : scoreP[0] > scoreP[1] ? "  -  Player 1 wins!" : "  -  Player 2 wins!";
			}
			panel("Splash down", l1, "CROSS play again    |    CIRCLE title");
		}
		else if (paused) panel("Paused", "The rival dragons will wait.", "CROSS resume    |    TRIANGLE quit");
	}
};

VULKAN_EXAMPLE_MAIN()
