// srv_extra_sp_halo.cpp - the SPHeadHalo extra (srv_extra_sp_halo.h): a purple glowing particle ring above the
// head selected unit. The template is srv_extra_visible_outline.cpp (the contribution guide's worked example).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "srv_extra_sp_halo.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "c5r/heightfield/heightfield.h"
#include "feed/srv_feed.h"

#if defined(_MSC_VER)
#pragma comment(lib, "d3dcompiler.lib")
#endif

namespace srvextras {

namespace {

using c5r::Err;
using c5r::Status;
using c5r::heightfield::HeightGrid;

const char kShader[] =
    "cbuffer C : register(b0) { row_major float4x4 VP; float4 Colour; float4 Time; };\n"
    "struct VI { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
    "struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
    "VO vs_main(VI i) { VO o; o.pos = mul(float4(i.pos, 1.0), VP); o.uv = i.uv; o.col = i.col; return o; }\n"
    "float4 ps_main(VO i) : SV_Target {\n"
    "  float u = i.uv.x;\n"
    "  float v = i.uv.y;\n"
    "  float d = abs(u - 0.5) * 2.0;\n"
    "  float band = saturate(1.0 - d);\n"
    "  float a = pow(band, 3.0) * i.col.a * Colour.a;\n"
    "  float core = exp(-pow((u - 0.5) / 0.08, 2.0));\n"
    "  a += core * i.col.a * 0.6;\n"
    "  float shimmer = 0.85 + 0.15 * sin(v * 6.2831853 + Time.x * 3.0);\n"
    "  float3 col = lerp(float3(0.30, 0.02, 0.75), float3(0.85, 0.55, 1.0), core);\n"
    "  return float4(col * i.col.rgb * Colour.rgb * shimmer, a); }\n";

struct Constants
{
    float vp[16];
    float colour[4];
    float time[4];
};
static_assert(sizeof(Constants) == 96, "Constants layout");

template <class T>
void SafeRelease(T*& p)
{
    if (p)
    {
        p->Release();
        p = nullptr;
    }
}

bool Finite(float v)
{
    return isfinite(v) != 0;
}

Status Hr(HRESULT hr, const char* what)
{
    if (SUCCEEDED(hr))
        return Status::Ok();
    char b[128];
    snprintf(b, sizeof(b), "%s failed (0x%08lX)", what, (unsigned long)hr);
    return Status::fail(hr == E_OUTOFMEMORY ? Err::OutOfMemory : Err::Device, b);
}

Status Compile(const char* entry, const char* target, ID3DBlob** out)
{
    ID3DBlob* err = nullptr;
    const HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "sp_head_halo", nullptr, nullptr, entry, target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &err);
    if (FAILED(hr))
    {
        std::string m = std::string("D3DCompile ") + entry;
        if (err)
            m += std::string(": ") + (const char*)err->GetBufferPointer();
        SafeRelease(err);
        return Status::fail(Err::Device, m);
    }
    SafeRelease(err);
    return Status::Ok();
}

// The world position of an axial point (q, r) with the grid's placement, as c5r::arc::plotToWorldXY places a plot's
// centre, and the ground's height there.
void AxialToWorld(const HeightGrid& g, float hx, float hy, float lift, float out[3])
{
    const float* m = g.hexToWorld;
    const float sxs = hx * m[0] + hy * m[4] + m[12];
    const float sys = hx * m[1] + hy * m[5] + m[13];
    out[0] = sxs * g.sx - g.ox;
    out[1] = sys * g.sy - g.oy;
    out[2] = c5r::heightfield::heightAtSample(g, (int)floorf(sxs), (int)floorf(sys)) + lift;
}

// The world position of the camera in a row-vector view-projection (clip = (x, y, z, 1) M): row 3 of M^-1.
bool CameraPos(const float m[16], float out[3])
{
    float a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j)
            a[i][j] = j < 4 ? m[i * 4 + j] : (j - 4 == i ? 1.0f : 0.0f);
    for (int col = 0; col < 4; ++col)
    {
        int pivot = col;
        for (int row = col + 1; row < 4; ++row)
            if (fabsf(a[row][col]) > fabsf(a[pivot][col]))
                pivot = row;
        if (!(fabsf(a[pivot][col]) > 1e-9f))
            return false;
        if (pivot != col)
            for (int j = 0; j < 8; ++j)
            {
                const float t = a[col][j];
                a[col][j] = a[pivot][j];
                a[pivot][j] = t;
            }
        const float d = a[col][col];
        for (int j = 0; j < 8; ++j)
            a[col][j] /= d;
        for (int row = 0; row < 4; ++row)
        {
            if (row == col)
                continue;
            const float f = a[row][col];
            if (f == 0)
                continue;
            for (int j = 0; j < 8; ++j)
                a[row][j] -= f * a[col][j];
        }
    }
    const float w = a[3][7];
    if (!(fabsf(w) > 1e-9f))
        return false;
    out[0] = a[3][4] / w;
    out[1] = a[3][5] / w;
    out[2] = a[3][6] / w;
    return Finite(out[0]) && Finite(out[1]) && Finite(out[2]);
}

#if 0
// A soft purple glow: white-lilac at the centre, a violet rim, alpha falling as (1 - r)^2.2.
void MakeGlowTexture(uint8_t* px, int n)
{
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            const float dx = (x + 0.5f) / (float)n * 2.0f - 1.0f;
            const float dy = (y + 0.5f) / (float)n * 2.0f - 1.0f;
            const float r = sqrtf(dx * dx + dy * dy);
            const float k = r >= 1.0f ? 0.0f : powf(1.0f - r, 2.2f);
            const float core = r < 1.0f ? powf(1.0f - r, 8.0f) : 0.0f;
            uint8_t* p = px + ((size_t)y * n + x) * 4;
            const float cr = 0.92f + 0.08f * core;
            const float cg = 0.55f + 0.45f * core;
            const float cb = 1.00f;
            p[0] = (uint8_t)(cr * 255.0f);
            p[1] = (uint8_t)(cg * 255.0f);
            p[2] = (uint8_t)(cb * 255.0f);
            p[3] = (uint8_t)(k * 255.0f);
        }
}
#endif

bool SameSelection(const HaloSelection& a, const HaloSelection& b)
{
    return a.have == b.have && a.owner == b.owner && a.id == b.id && a.x == b.x && a.y == b.y;
}

}  // namespace

// ---- the GPU pass ------------------------------------------------------------------------------------------------------

HaloRenderer::HaloRenderer() {}
HaloRenderer::~HaloRenderer()
{
    release();
}

void HaloRenderer::release()
{
    SafeRelease(m_vs);
    SafeRelease(m_ps);
    SafeRelease(m_layout);
    SafeRelease(m_vb);
    SafeRelease(m_cb);
    SafeRelease(m_blend);
    SafeRelease(m_depth);
    SafeRelease(m_noDepth);
    SafeRelease(m_raster);
    m_capacity = m_count = 0;
}

Status HaloRenderer::init(ID3D11Device* dev)
{
    release();
    if (!dev)
        return Status::fail(Err::Device, "no device");
    ID3DBlob* vsb = nullptr;
    ID3DBlob* psb = nullptr;
    Status st = Compile("vs_main", "vs_5_0", &vsb);
    if (st.ok())
        st = Compile("ps_main", "ps_5_0", &psb);
    if (st.ok())
        st = Hr(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &m_vs), "CreateVertexShader");
    if (st.ok())
        st = Hr(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &m_ps), "CreatePixelShader");
    SafeRelease(vsb);
    SafeRelease(psb);
    if (!st.ok())
    {
        release();
        return st;
    }

    const D3D11_INPUT_ELEMENT_DESC el[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ID3DBlob* vsb2 = nullptr;
    st = Compile("vs_main", "vs_5_0", &vsb2);
    if (st.ok())
        st = Hr(dev->CreateInputLayout(el, 3, vsb2->GetBufferPointer(), vsb2->GetBufferSize(), &m_layout), "CreateInputLayout");
    SafeRelease(vsb2);
    if (!st.ok())
    {
        release();
        return st;
    }

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = sizeof(Constants);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (!st.ok() || FAILED(dev->CreateBuffer(&bd, nullptr, &m_cb)))
    {
        release();
        return Status::fail(Err::Device, "CreateBuffer (the halo's constants)");
    }

    D3D11_BLEND_DESC bl = {};
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;   // the destination's alpha is kept: the server's picture is
    bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;   // composited by it
    bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(dev->CreateBlendState(&bl, &m_blend)))
    {
        release();
        return Status::fail(Err::Device, "CreateBlendState");
    }

    D3D11_DEPTH_STENCIL_DESC ds = {};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&ds, &m_depth)))
    {
        release();
        return Status::fail(Err::Device, "CreateDepthStencilState");
    }
    ds.DepthEnable = FALSE;
    if (FAILED(dev->CreateDepthStencilState(&ds, &m_noDepth)))
    {
        release();
        return Status::fail(Err::Device, "CreateDepthStencilState (no depth)");
    }

    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rs, &m_raster)))
    {
        release();
        return Status::fail(Err::Device, "CreateRasterizerState");
    }

    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = 4096 * sizeof(HaloVertex);
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&vbd, nullptr, &m_vb)))
    {
        release();
        return Status::fail(Err::Device, "CreateBuffer (the halo's vertices)");
    }
    m_capacity = 4096;
    return Status::Ok();
}

Status HaloRenderer::draw(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv,
                          uint32_t w, uint32_t h, const float viewProj[16], const std::vector<HaloVertex>& verts,
                          double nowMs)
{
    m_count = 0;
    if (!ready() || !ctx)
        return Status::fail(Err::Device, "the halo's pass is not initialised");
    if (!rtv || w == 0 || h == 0 || !viewProj)
        return Status::fail(Err::BadLayout, "no target");
    if (verts.empty())
        return Status::Ok();
    for (int i = 0; i < 16; ++i)
        if (!Finite(viewProj[i]))
            return Status::fail(Err::BadLayout, "the camera's matrix is not finite");
    if (verts.size() > m_capacity)
        return Status::fail(Err::OutOfMemory, "the halo's vertex buffer is too small");

    // the context's state, put back at the end
    ID3D11RenderTargetView* oRtv = nullptr;
    ID3D11DepthStencilView* oDsv = nullptr;
    ctx->OMGetRenderTargets(1, &oRtv, &oDsv);
    ID3D11BlendState* oBlend = nullptr;
    float oFactor[4];
    UINT oMask = 0;
    ctx->OMGetBlendState(&oBlend, oFactor, &oMask);
    ID3D11DepthStencilState* oDepth = nullptr;
    UINT oRef = 0;
    ctx->OMGetDepthStencilState(&oDepth, &oRef);
    ID3D11RasterizerState* oRaster = nullptr;
    ctx->RSGetState(&oRaster);
    UINT nVp = 1;
    D3D11_VIEWPORT oVp = {};
    ctx->RSGetViewports(&nVp, &oVp);
    ID3D11InputLayout* oLayout = nullptr;
    ctx->IAGetInputLayout(&oLayout);
    D3D11_PRIMITIVE_TOPOLOGY oTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ctx->IAGetPrimitiveTopology(&oTopo);
    ID3D11Buffer* oVb = nullptr;
    UINT oStride = 0, oOff = 0;
    ctx->IAGetVertexBuffers(0, 1, &oVb, &oStride, &oOff);
    ID3D11VertexShader* oVs = nullptr;
    ctx->VSGetShader(&oVs, nullptr, nullptr);
    ID3D11PixelShader* oPs = nullptr;
    ctx->PSGetShader(&oPs, nullptr, nullptr);
    ID3D11Buffer* oVcb = nullptr;
    ctx->VSGetConstantBuffers(0, 1, &oVcb);
    ID3D11Buffer* oPcb = nullptr;
    ctx->PSGetConstantBuffers(0, 1, &oPcb);

    D3D11_MAPPED_SUBRESOURCE ms = {};
    if (FAILED(ctx->Map(m_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms)))
    {
        ctx->OMSetRenderTargets(1, &oRtv, oDsv);
        SafeRelease(oRtv);
        SafeRelease(oDsv);
        return Status::fail(Err::Device, "Map (the halo's vertices)");
    }
    memcpy(ms.pData, verts.data(), verts.size() * sizeof(HaloVertex));
    ctx->Unmap(m_vb, 0);

    Constants c = {};
    for (int i = 0; i < 16; ++i)
        c.vp[i] = viewProj[i];
    c.colour[0] = c.colour[1] = c.colour[2] = c.colour[3] = 1.0f;
    c.time[0] = (float)(nowMs * 0.001);
    c.time[1] = c.time[2] = c.time[3] = 0.0f;
    if (FAILED(ctx->Map(m_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms)))
    {
        ctx->OMSetRenderTargets(1, &oRtv, oDsv);
        SafeRelease(oRtv);
        SafeRelease(oDsv);
        return Status::fail(Err::Device, "Map (the halo's constants)");
    }
    memcpy(ms.pData, &c, sizeof(c));
    ctx->Unmap(m_cb, 0);

    ctx->OMSetRenderTargets(1, &rtv, dsv);
    const float factor[4] = {0, 0, 0, 0};
    ctx->OMSetBlendState(m_blend, factor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(dsv ? m_depth : m_noDepth, 0);
    ctx->RSSetState(m_raster);
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)w;
    vp.Height = (float)h;
    vp.MaxDepth = 1.0f;
    ctx->RSSetViewports(1, &vp);
    ctx->IASetInputLayout(m_layout);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT stride = sizeof(HaloVertex), off = 0;
    ctx->IASetVertexBuffers(0, 1, &m_vb, &stride, &off);
    ctx->VSSetShader(m_vs, nullptr, 0);
    ctx->PSSetShader(m_ps, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &m_cb);
    ctx->PSSetConstantBuffers(0, 1, &m_cb);
    ctx->Draw((UINT)verts.size(), 0);
    m_count = (uint32_t)verts.size();

    ctx->OMSetRenderTargets(1, &oRtv, oDsv);
    ctx->OMSetBlendState(oBlend, oFactor, oMask);
    ctx->OMSetDepthStencilState(oDepth, oRef);
    ctx->RSSetState(oRaster);
    if (nVp)
        ctx->RSSetViewports(1, &oVp);
    ctx->IASetInputLayout(oLayout);
    if (oTopo != D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED)
        ctx->IASetPrimitiveTopology(oTopo);
    if (oVb)
        ctx->IASetVertexBuffers(0, 1, &oVb, &oStride, &oOff);
    ctx->VSSetShader(oVs, nullptr, 0);
    ctx->PSSetShader(oPs, nullptr, 0);
    if (oVcb)
        ctx->VSSetConstantBuffers(0, 1, &oVcb);
    if (oPcb)
        ctx->PSSetConstantBuffers(0, 1, &oPcb);
    SafeRelease(oRtv);
    SafeRelease(oDsv);
    SafeRelease(oBlend);
    SafeRelease(oDepth);
    SafeRelease(oRaster);
    SafeRelease(oLayout);
    SafeRelease(oVb);
    SafeRelease(oVs);
    SafeRelease(oPs);
    SafeRelease(oVcb);
    SafeRelease(oPcb);
    return Status::Ok();
}

// ---- the CPU geometry --------------------------------------------------------------------------------------------------

Status BuildHalo(const float baseIn[3], const HaloParams& p, const float camPos[3], double nowMs,
                 std::vector<HaloVertex>& out)
{
    out.clear();
    if (!(p.ringRadius > 0.0f && p.ringRadius <= 32.0f) || !(p.spriteSize > 0.0f && p.spriteSize <= 16.0f) ||
        !(p.ringHeight >= 0.0f && p.ringHeight <= 64.0f) || p.sprites < 4 || p.sprites > 64)
        return Status::fail(Err::BadLayout, "the halo's parameters are outside their ranges");
    for (int i = 0; i < 3; ++i)
        if (!Finite(baseIn[i]))
            return Status::fail(Err::BadLayout, "the unit's position is not finite");
    for (int i = 0; i < 3; ++i)
        if (!Finite(camPos[i]))
            return Status::fail(Err::BadLayout, "the camera is not finite");
    float base[3] = {baseIn[0], baseIn[1], baseIn[2]};

    const double now = nowMs * 0.001;
    const float spin = (float)(now * p.spinHz * 6.283185307179586);
    const float pulse = (float)(now * p.pulseHz * 6.283185307179586);
    const float cz = base[2] + p.ringHeight;

    // a solid band lying in the world's x-y plane, at the ring's height
    const float R = p.ringRadius;
    const float halfW = p.ringWidth * R;
    const float inner = R - halfW, outer = R + halfW;
    const int segs = 96;
    const float zc = cz + 0.3f * sinf((float)now * 1.1f);
    const float alpha = 0.75f + 0.25f * sinf(pulse);
    for (int i = 0; i < segs; ++i)
    {
        const float a0 = spin + 6.283185307179586f * (float)i / (float)segs;
        const float a1 = spin + 6.283185307179586f * (float)(i + 1) / (float)segs;
        const float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        const float v0 = (float)i / (float)segs, v1 = (float)(i + 1) / (float)segs;
        auto vtx = [&](float x, float y, float u, float v) {
            HaloVertex q;
            q.x = x;
            q.y = y;
            q.z = zc;
            q.u = u;
            q.v = v;
            q.r = q.g = q.b = 1.0f;
            q.a = alpha;
            out.push_back(q);
        };
        vtx(base[0] + c0 * inner, base[1] + s0 * inner, 0.0f, v0);
        vtx(base[0] + c0 * outer, base[1] + s0 * outer, 1.0f, v0);
        vtx(base[0] + c1 * outer, base[1] + s1 * outer, 1.0f, v1);
        vtx(base[0] + c0 * inner, base[1] + s0 * inner, 0.0f, v0);
        vtx(base[0] + c1 * outer, base[1] + s1 * outer, 1.0f, v1);
        vtx(base[0] + c1 * inner, base[1] + s1 * inner, 0.0f, v1);
    }
    return Status::Ok();
}

// ---- the extra ---------------------------------------------------------------------------------------------------------

SPHeadHalo::SPHeadHalo(HaloLogFn log, void* logCtx) : m_log(log), m_logCtx(logCtx) {}

void SPHeadHalo::say(const char* fmt, ...)
{
    if (!m_log)
        return;
    char b[512];
    va_list v;
    va_start(v, fmt);
    vsnprintf(b, sizeof(b), fmt, v);
    va_end(v);
    m_log(m_logCtx, b);
}

void SPHeadHalo::fail(const std::string& why)
{
    if (m_failed)
        return;
    m_failed = true;
    say("LOUD: SPHeadHalo: %s: the extra is off for this session", why.c_str());
}

void SPHeadHalo::setWait(Wait w)
{
    if (w == m_wait)
        return;
    m_wait = w;
    if (w == kWaitGrid)
    {
        waits[kWaitGrid]++;
        say("SPHeadHalo: waiting for the height field");
    }
    else if (w == kWaitSelection)
    {
        waits[kWaitSelection]++;
        say("SPHeadHalo: waiting for a selected unit");
    }
    else
        say("SPHeadHalo: in effect");
}

void SPHeadHalo::configure(bool extraOn, const char* whyOff)
{
    m_on = extraOn;
    if (!m_on)
        say("SPHeadHalo: off: %s", whyOff ? whyOff : "the option is off");
}

Status SPHeadHalo::initDevice(ID3D11Device* dev)
{
    const Status st = m_r.init(dev);
    if (!st.ok())
    {
        fail(st.str());
        return st;
    }
    m_haveDevice = true;
    return Status::Ok();
}

void SPHeadHalo::releaseDevice()
{
    m_r.release();
    m_haveDevice = false;
}

void SPHeadHalo::onBatch(const SrvFeed::Batch& b)
{
    if (!on())
        return;
    for (const SrvFeed::Event& e : b.events)
    {
        if (e.kind != SrvFeed::kUiMirror)
            continue;
        if (e.flags == 11)   // proxy_ui_bridge.h kKindSelectedUnit
        {
            HaloSelection s;
            s.owner = e.a[0];
            s.id = e.a[1];
            s.x = e.a[2];
            s.y = e.a[3];
            s.have = s.owner >= 0 && s.id >= 0;
            if (!SameSelection(s, m_sel))
            {
                m_sel = s;
                m_havePos = false;
                selections++;
                say("SPHeadHalo: selected unit %d of player %d at plot (%d, %d)%s", s.id, s.owner, s.x, s.y,
                    s.have ? "" : " (none)");
            }
        }
        else if (e.flags == 6 && m_sel.have)   // kKindUnitPosition: the unit's world position (e.plot = its player)
        {
            if (e.a[0] != m_sel.id || e.plot != m_sel.owner)
                continue;
            float v[3];
            memcpy(v, &e.a[1], sizeof(v));   // a[1..3] are the x, y, z float bits
            m_pos[0] = v[0];
            m_pos[1] = v[1];
            m_pos[2] = v[2];
            m_havePos = true;
        }
    }
}

void SPHeadHalo::frame(ID3D11DeviceContext* ctx, const HaloFrame& f)
{
    frames++;
    if (!on())
        return;
    if (!m_sel.have)
    {
        setWait(kWaitSelection);
        return;
    }
    float base[3] = {0, 0, 0};
    bool haveBase = false;
    if (m_sel.x >= 0 && m_sel.y >= 0)
    {
        if (!f.grid)
        {
            setWait(kWaitGrid);
            return;
        }
        AxialToWorld(*f.grid, (float)(m_sel.x - (m_sel.y >> 1)), (float)m_sel.y, 0.0f, base);
        haveBase = true;
    }
    else if (m_havePos)
    {
        base[0] = m_pos[0];
        base[1] = m_pos[1];
        base[2] = m_pos[2];
        haveBase = true;
    }
    if (!haveBase)
    {
        setWait(kWaitSelection);
        return;
    }
    setWait(kWaitNone);
    if (!m_haveDevice || !m_r.ready())
        return;

    m_clock = f.nowMs * 0.001;
    float cam[3] = {0, 0, 0};
    if (!CameraPos(f.viewProj, cam))
    {
        buildErrors++;
        if (buildErrors <= 3)
            say("SPHeadHalo: the camera's view-projection could not be read (frame %lld)", (long long)frames);
        return;
    }
    std::vector<HaloVertex> verts;
    const Status st = BuildHalo(base, params, cam, f.nowMs, verts);
    if (!st.ok())
    {
        buildErrors++;
        if (buildErrors <= 3)
            say("SPHeadHalo: build refused: %s", st.str().c_str());
        return;
    }
    m_lastVertices = (int64_t)verts.size();
    const Status d = m_r.draw(ctx, f.rtv, nullptr, f.width, f.height, f.viewProj, verts, f.nowMs);   // no depth test
    if (!d.ok())
    {
        drawErrors++;
        fail(d.str());
        return;
    }
    drawn++;
}

void SPHeadHalo::totalsLine(char* out, size_t n) const
{
    snprintf(out, n,
             "SPHeadHalo: frames %lld, drawn %lld, selections %lld, waits (grid %lld, selection %lld), vertices %lld, "
             "draw errors %lld, build errors %lld",
             (long long)frames, (long long)drawn, (long long)selections, (long long)waits[kWaitGrid],
             (long long)waits[kWaitSelection], (long long)m_lastVertices, (long long)drawErrors, (long long)buildErrors);
}

}  // namespace srvextras
