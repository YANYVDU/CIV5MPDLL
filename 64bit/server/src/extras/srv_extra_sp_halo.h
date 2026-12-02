// srv_extra_sp_halo.h - the extra SPHeadHalo ([Extras] SPHeadHalo, a visual addition, default 0): a ring of
// glowing purple particles above the head of the head selected unit, like an angel's halo.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Input: the head selected unit, as one UI-bridge record (proxy_ui_bridge.h kKindSelectedUnit: owner, unit id and
// its plot x, y) that arrives in the feed as kUiMirror, flags = the record kind; the plot's ground from the
// scene's height field. Display only: it reads nothing else and writes nothing but its own draw into the scene's
// colour target.
//
// Three parts, each testable alone:
//   HaloBuild     the CPU geometry: a selection + the height field -> billboard sprites (no device)
//   HaloRenderer  the GPU pass: its own small shaders, additive blend and depth states, a dynamic vertex buffer,
//                 a procedural soft-glow texture
//   SPHeadHalo    the extra: its effective state, the selection from the batches, the animation clock, the
//                 fallbacks and its one log line per cause
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>
#include "c5r/heightfield/heightfield.h"
#include "c5r/status.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11DepthStencilView;
struct ID3D11VertexShader;
struct ID3D11PixelShader;
struct ID3D11InputLayout;
struct ID3D11Buffer;
struct ID3D11BlendState;
struct ID3D11DepthStencilState;
struct ID3D11RasterizerState;
struct ID3D11ShaderResourceView;
struct ID3D11SamplerState;
namespace SrvFeed { struct Batch; }

namespace srvextras {

struct HaloParams
{
	float ringRadius = 26.0f;      // world units (a hex is about 64 wide)
	float ringHeight = 12.0f;     // world units above the ground sample of the unit's plot
	float spriteSize = 3.6f;      // world units, the billboard's side
	int sprites = 24;             // glow sprites in the ring (4..64)
	float ringWidth = 0.35f;        // half the band's width as a fraction of the radius (0.05..0.5)
	float spinHz = 0.35f;         // turns a second
	float pulseHz = 0.7f;         // the brightness' pulse
};

struct HaloVertex   // 32 bytes
{
	float x, y, z;   // world position
	float u, v;      // the glow texture's coordinate
	float r, g, b, a;
};

struct HaloSelection
{
	bool have = false;      // a unit is selected (owner and id >= 0)
	int32_t owner = -1, id = -1;
	int32_t x = 0, y = 0;   // the unit's plot
};

// The billboard sprites of one frame: a ring around a point above the unit's head and a larger core glow, the
// sprites turned toward camPos (world position of the camera). base: the unit's ground point (the plot's centre
// from the height field, or the last position the EXE posted for it). Errors (out left empty): BadLayout for
// params outside their ranges, or a base or camera position that is not finite.
c5r::Status BuildHalo(const float base[3], const HaloParams& p, const float camPos[3], double nowMs,
                      std::vector<HaloVertex>& out);

// The GPU pass: additive blending (the destination's alpha is kept, the server's picture is composited by its
// alpha), depth test LESS_EQUAL against the scene's depth and no depth write, no culling.
class HaloRenderer
{
public:
	HaloRenderer();
	~HaloRenderer();
	HaloRenderer(const HaloRenderer&) = delete;
	HaloRenderer& operator=(const HaloRenderer&) = delete;
	// The shaders (compiled from source with D3DCompile), the states and the glow texture on this device.
	c5r::Status init(ID3D11Device* dev);
	void release();
	bool ready() const { return m_vs != nullptr; }
	// One draw with viewProj (row vectors, clip = (x, y, z, 1) M) into colour and depth (depth may be null: no
	// depth test), viewport w x h. The context's state is saved and put back.
	c5r::Status draw(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv, uint32_t w,
	                 uint32_t h, const float viewProj[16], const std::vector<HaloVertex>& verts, double nowMs);
	uint32_t vertexCount() const { return m_count; }

private:
	ID3D11VertexShader* m_vs = nullptr;
	ID3D11PixelShader* m_ps = nullptr;
	ID3D11InputLayout* m_layout = nullptr;
	ID3D11Buffer* m_vb = nullptr;
	ID3D11Buffer* m_cb = nullptr;
	ID3D11BlendState* m_blend = nullptr;
	ID3D11DepthStencilState* m_depth = nullptr;
	ID3D11DepthStencilState* m_noDepth = nullptr;
	ID3D11RasterizerState* m_raster = nullptr;
	uint32_t m_capacity = 0;   // vertices the buffer holds
	uint32_t m_count = 0;      // vertices drawn last
};

// What the extra is given each frame.
struct HaloFrame
{
	const c5r::heightfield::HeightGrid* grid = nullptr;   // null: no height field yet
	ID3D11RenderTargetView* rtv = nullptr;
	ID3D11DepthStencilView* dsv = nullptr;
	uint32_t width = 0, height = 0;
	float viewProj[16] = {};
	double nowMs = 0;   // the frame's clock, milliseconds (the animation)
};

typedef void (*HaloLogFn)(void* ctx, const char* line);

// The extra itself. Every call on the render thread.
class SPHeadHalo
{
public:
	// The input that is missing (E6), for its one log line and the counters
	enum Wait { kWaitNone = 0, kWaitGrid, kWaitSelection, kWaitCount };

	explicit SPHeadHalo(HaloLogFn log = nullptr, void* logCtx = nullptr);
	// The effective state from the options (Vp64Opt::Extra(o, kSPHeadHalo)).
	void configure(bool extraOn, const char* whyOff);
	bool on() const { return m_on && !m_failed; }
	bool failed() const { return m_failed; }
	c5r::Status initDevice(ID3D11Device* dev);   // a failure switches the extra off for the session (one line)
	void releaseDevice();
	// The feed's batches: the head selected unit and its plot (proxy_ui_bridge.h kKindSelectedUnit).
	void onBatch(const SrvFeed::Batch& b);
	// One frame: build and draw. Nothing when off; an input missing draws nothing (one line when it goes missing,
	// one when it is back); a draw error switches the extra off for the session.
	void frame(ID3D11DeviceContext* ctx, const HaloFrame& f);
	void totalsLine(char* out, size_t n) const;

	HaloParams params;
	float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // the sprites' own colour comes from the glow texture

	// counters
	int64_t frames = 0, drawn = 0, selections = 0, waits[kWaitCount] = {}, drawErrors = 0, buildErrors = 0;

private:
	void say(const char* fmt, ...);
	void fail(const std::string& why);
	void setWait(Wait w);
	HaloLogFn m_log;
	void* m_logCtx;
	bool m_on = false, m_failed = false;
	Wait m_wait = kWaitNone;
	HaloRenderer m_r;
	bool m_haveDevice = false;
	HaloSelection m_sel;
	float m_pos[3] = {0, 0, 0};   // the last world position the EXE posted for the selected unit (kind 6)
	bool m_havePos = false;
	double m_clock = 0;   // seconds, the frame's clock
	std::vector<HaloVertex> m_verts;
	int64_t m_lastVertices = 0;
};

}  // namespace srvextras
