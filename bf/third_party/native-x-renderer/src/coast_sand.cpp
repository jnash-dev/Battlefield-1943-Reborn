// NativeXRenderer - the custom map's coast (coast_sand.h).
#include "coast_sand.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <rex/logging.h>
#include <native_x_renderer/native_x_renderer.h>
#include "glsl.h"
#include "terrain.h"
#include "sky.h"
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
using namespace Diligent;
namespace native_x_renderer {
namespace {
bool Enabled() {
  // On by default in the distributable fork: NXR_COAST_SAND=0 is the opt-out. A client with no
  // data/coast_sand files just gets the warning from Load() and the stock beach.
  static const bool on = [] { const char* v = std::getenv("NXR_COAST_SAND"); return !v || !*v || std::atoi(v) != 0; }();
  return on;
}
std::filesystem::path Folder() {
#ifdef _WIN32
  wchar_t p[MAX_PATH] = {}; const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
  std::filesystem::path exe(std::wstring(p, n));
#else
  char p[4096] = {}; const ssize_t n = readlink("/proc/self/exe", p, sizeof(p) - 1);
  std::filesystem::path exe(std::string(p, n > 0 ? size_t(n) : 0));
#endif
  return exe.parent_path() / "data" / "coast_sand";
}
std::vector<uint8_t> Read(const std::filesystem::path& path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
struct Constants {
  float wvp[4][4];
  float ndc_scale[4], ndc_offset[4];
  float light[4];
  // The frame's terrain heightfield, so vertices sit on the ground as drawn.
  float tscale[4], toffset[4], tuv[4], theight[4];
};
constexpr const char* kCommon = R"GLSL(
#version 450
layout(std140, set = 0, binding = 0) uniform SandConstants {
  vec4 k_wvp[4];
  vec4 k_ndc_scale, k_ndc_offset;
  vec4 k_light;
  vec4 k_tscale, k_toffset, k_tuv, k_theight;
};
)GLSL";
constexpr const char* kVS = R"GLSL(
layout(std430, set = 0, binding = 1) readonly buffer CoastVerts { vec4 g_v[]; };
layout(set = 0, binding = 4) uniform sampler2DArray g_height;
layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_alpha;
layout(location = 2) out float v_band;
float Texel(ivec2 p) {
  int n = max(int(k_theight.y), 1);
  p = clamp(p, ivec2(0), ivec2(n - 1));
  float h = texelFetch(g_height, ivec3(p, 0), 0).r;
  if (k_theight.x == 1.0) return float(packHalf2x16(vec2(h, 0.0)) & 0xFFFFu) / 65535.0;
  if (k_theight.x == 2.0) {
    float b = round(h * 32767.0);
    return (b < 0.0 ? b + 65536.0 : b) / 65535.0;
  }
  return h;
}
float Height(vec2 xz) {
  vec2 g = (xz - k_toffset.xz) / k_tscale.xz;
  vec2 t = (g * k_tuv.xy + k_tuv.zw) * k_theight.y - 0.5;
  ivec2 i = ivec2(floor(t));
  vec2 f = t - vec2(i);
  float a = mix(Texel(i), Texel(i + ivec2(1, 0)), f.x);
  float b = mix(Texel(i + ivec2(0, 1)), Texel(i + ivec2(1, 1)), f.x);
  return mix(a, b, f.y) * k_tscale.y + k_toffset.y;
}
void main() {
  uint i = uint(gl_VertexIndex) * 2u;
  vec4 a = g_v[i], b = g_v[i + 1u];
  // Lay the mesh on the ground the game draws, not on the heightfield file's
  // heights (which the terrain renders up to 0.6 m above).
  // 0.25 m clears terrain curvature between the 4 m vertices without visibly floating.
  if (k_theight.w > 0.5) a.y = Height(a.xz) + 0.25;
  vec4 p = vec4(a.xyz, 1.0);
  vec4 clip = vec4(dot(k_wvp[0], p), dot(k_wvp[1], p), dot(k_wvp[2], p), dot(k_wvp[3], p));
  clip.xyz = clip.xyz * k_ndc_scale.xyz + k_ndc_offset.xyz * clip.w;
  gl_Position = clip;
  v_uv = vec2(a.w, b.x);
  v_alpha = b.y;
  v_band = b.z;
}
)GLSL";
constexpr const char* kPS = R"GLSL(
layout(set = 0, binding = 2) uniform sampler2D g_sand;
layout(set = 0, binding = 3) uniform sampler2D g_sceneDepth;
layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_alpha;
layout(location = 2) in float v_band;
layout(location = 0) out vec4 o_color;
void main() {
  // As the ring pass: only where nothing stands in front of the paint.
  float scene = 0.1 / max(texelFetch(g_sceneDepth, ivec2(gl_FragCoord.xy), 0).r, 1e-7);
  float here = 0.1 / max(gl_FragCoord.z, 1e-7);
  // Grass/undergrowth cards stand up to ~1 m over the terrain: paint over them.
  // Taller things (players, vehicles, rocks) still hide the sand.
  bool covered = scene < here - 3.00;
  // sand.bin's left half is shore sand, right half is the lighter inland band.
  vec3 shore = texture(g_sand, vec2(v_uv.x * 0.5, v_uv.y)).rgb;
  vec3 light = texture(g_sand, vec2(0.5 + v_uv.x * 0.5, v_uv.y)).rgb;
  vec3 sand = mix(shore, light, clamp(v_band, 0.0, 1.0));
  vec3 lit = sand * max(k_light.rgb, vec3(0.25));
  float a = clamp(v_alpha, 0.0, 1.0) * k_light.a;
  if (covered) discard;
  o_color = vec4(lit * a, a);  // premultiplied
}
)GLSL";
RefCntAutoPtr<IShader> MakeShader(IRenderDevice* device, SHADER_TYPE type, const char* body, const char* name) {
  RefCntAutoPtr<IShader> shader;
  std::vector<uint32_t> spirv = CompileGlsl(type == SHADER_TYPE_VERTEX ? GlslStage::kVertex : GlslStage::kPixel,
                                            std::string(kCommon) + body, name);
  if (spirv.empty()) return shader;
  ShaderCreateInfo info;
  info.Desc.Name = name; info.Desc.ShaderType = type; info.Desc.UseCombinedTextureSamplers = true;
  info.ByteCode = spirv.data(); info.ByteCodeSize = spirv.size() * sizeof(uint32_t);
  device->CreateShader(info, &shader);
  return shader;
}
}  // namespace
bool CoastSandOn() { return Enabled(); }
bool CoastSand::Start(IRenderDevice* device) {
  if (!tried_) {
    tried_ = true; device_ = device;
    vs_ = MakeShader(device, SHADER_TYPE_VERTEX, kVS, "NativeXRenderer coast sand VS");
    ps_ = MakeShader(device, SHADER_TYPE_PIXEL, kPS, "NativeXRenderer coast sand PS");
    BufferDesc d; d.Name = "NativeXRenderer coast sand constants"; d.Usage = USAGE_DYNAMIC;
    d.BindFlags = BIND_UNIFORM_BUFFER; d.CPUAccessFlags = CPU_ACCESS_WRITE; d.Size = sizeof(Constants);
    device->CreateBuffer(d, nullptr, &constants_);
    ready_ = vs_ && ps_ && constants_;
    if (!ready_) REXLOG_ERROR("[native_x_renderer] coast sand: shaders or constants failed");
  }
  return ready_;
}
bool CoastSand::Load(IRenderDevice* device, IDeviceContext* context) {
  if (mesh_ && sand_) return true;
  const auto folder = Folder();
  const auto mb = Read(folder / "mesh.bin"), sb = Read(folder / "sand.bin");
  if (mb.size() < 24 || sb.size() < 256 * 256 * 4) {
    static bool said = false;
    if (!said) { said = true; REXLOG_WARN("[native_x_renderer] coast sand: mesh.bin / sand.bin missing in {}", folder.string()); }
    return false;
  }
  // 8 floats per vertex: x, y, z, u, v, alpha, light-band weight, spare.
  const uint32_t count = uint32_t(mb.size() / (8 * sizeof(float)));
  std::vector<float> all;
  all.reserve(size_t(mb.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const float* p = reinterpret_cast<const float*>(mb.data()) + size_t(i) * 8;
    all.insert(all.end(), p, p + 8);
  }
  BufferDesc b; b.Name = "NativeXRenderer coast sand mesh"; b.Usage = USAGE_IMMUTABLE;
  b.BindFlags = BIND_SHADER_RESOURCE; b.Mode = BUFFER_MODE_STRUCTURED;
  b.ElementByteStride = 16; b.Size = all.size() * sizeof(float);
  BufferData data(all.data(), b.Size);
  device->CreateBuffer(b, &data, &mesh_);
  TextureDesc td; td.Name = "NativeXRenderer coast sand texture"; td.Type = RESOURCE_DIM_TEX_2D;
  td.Width = 256; td.Height = 256; td.Format = TEX_FORMAT_RGBA8_UNORM;
  // Full chain, uploaded at level 0 then generated: no subresource-count failure.
  td.MipLevels = 0; td.MiscFlags = MISC_TEXTURE_FLAG_GENERATE_MIPS;
  td.Usage = USAGE_DEFAULT; td.BindFlags = BIND_SHADER_RESOURCE | BIND_RENDER_TARGET;
  device->CreateTexture(td, nullptr, &sand_);
  if (!mesh_ || !sand_) return false;
  {
    Box box; box.MaxX = 256; box.MaxY = 256;
    TextureSubResData sub; sub.pData = sb.data(); sub.Stride = uint64_t(256) * 4;
    context->UpdateTexture(sand_, 0, 0, box, sub, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                           RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->GenerateMips(sand_->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
  }
  vertices_ = count;
  REXLOG_INFO("[native_x_renderer] coast sand: {} triangles from {}", vertices_ / 3, folder.string());
  return true;
}
CoastSand::Pass* CoastSand::GetPass(TEXTURE_FORMAT color, TEXTURE_FORMAT depth, uint8_t depth_func, uint32_t samples) {
  const auto key = std::make_tuple(int(color), int(depth), int(depth_func), int(samples));
  auto it = passes_.find(key);
  if (it != passes_.end()) return it->second.srb ? &it->second : nullptr;
  Pass& pass = passes_[key];
  GraphicsPipelineStateCreateInfo info;
  info.PSODesc.Name = "NativeXRenderer coast sand";
  info.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
  info.GraphicsPipeline.NumRenderTargets = 1;
  info.GraphicsPipeline.RTVFormats[0] = color;
  info.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;  // depth tested in the pixel shader
  info.GraphicsPipeline.SmplDesc.Count = Uint8(std::max(samples, 1u));
  info.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  info.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
  info.GraphicsPipeline.RasterizerDesc.ScissorEnable = True;
  info.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
  info.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
  RenderTargetBlendDesc& blend = info.GraphicsPipeline.BlendDesc.RenderTargets[0];
  blend.BlendEnable = True;
  blend.SrcBlend = BLEND_FACTOR_ONE; blend.DestBlend = BLEND_FACTOR_INV_SRC_ALPHA; blend.BlendOp = BLEND_OPERATION_ADD;
  blend.SrcBlendAlpha = BLEND_FACTOR_ZERO; blend.DestBlendAlpha = BLEND_FACTOR_ONE; blend.BlendOpAlpha = BLEND_OPERATION_ADD;
  blend.RenderTargetWriteMask = COLOR_MASK_RGB;
  info.pVS = vs_; info.pPS = ps_;
  ShaderResourceVariableDesc variables[] = {{SHADER_TYPE_VERTEX, "CoastVerts", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
                                            {SHADER_TYPE_VERTEX, "g_height", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
                                            {SHADER_TYPE_PIXEL, "g_sand", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
                                            {SHADER_TYPE_PIXEL, "g_sceneDepth", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}};
  SamplerDesc linear; linear.MinFilter = FILTER_TYPE_ANISOTROPIC; linear.MagFilter = FILTER_TYPE_LINEAR;
  linear.MaxAnisotropy = 8;  // mipped sand at a grazing angle: no moire stripes
  linear.AddressU = linear.AddressV = TEXTURE_ADDRESS_WRAP;
  SamplerDesc point; point.MinFilter = point.MagFilter = FILTER_TYPE_POINT;
  point.AddressU = point.AddressV = TEXTURE_ADDRESS_CLAMP;
  SamplerDesc height_point; height_point.MinFilter = height_point.MagFilter = FILTER_TYPE_POINT;
  height_point.AddressU = height_point.AddressV = height_point.AddressW = TEXTURE_ADDRESS_CLAMP;
  ImmutableSamplerDesc samplers[] = {{SHADER_TYPE_PIXEL, "g_sand", linear},
                                     {SHADER_TYPE_PIXEL, "g_sceneDepth", point},
                                     {SHADER_TYPE_VERTEX, "g_height", height_point}};
  info.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
  info.PSODesc.ResourceLayout.Variables = variables;
  info.PSODesc.ResourceLayout.NumVariables = uint32_t(std::size(variables));
  info.PSODesc.ResourceLayout.ImmutableSamplers = samplers;
  info.PSODesc.ResourceLayout.NumImmutableSamplers = uint32_t(std::size(samplers));
  device_->CreateGraphicsPipelineState(info, &pass.pso);
  if (!pass.pso) { REXLOG_ERROR("[native_x_renderer] coast sand: no pipeline for format {}", int(color)); return nullptr; }
  for (SHADER_TYPE stage : {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL})
    if (auto* v = pass.pso->GetStaticVariableByName(stage, "SandConstants")) v->Set(constants_);
  pass.pso->CreateShaderResourceBinding(&pass.srb, true);
  return pass.srb ? &pass : nullptr;
}
bool CoastSand::Draw(IRenderDevice* device, IDeviceContext* context, const TerrainFrame& t, double hour, float weather,
                     ITextureView* shadow, const float cascades[3][3][4], ITextureView* color_rtv, ITextureView* depth_srv) {
  if (!Enabled() || !device || !context || !color_rtv || !depth_srv || !t.valid || !t.partition_count || !t.height)
    return false;
  if (!Start(device) || !Load(device, context)) return false;
  ITexture* color = color_rtv->GetTexture();
  Pass* pass = GetPass(color_rtv->GetDesc().Format, depth_srv->GetDesc().Format,
                       TEX_FORMAT_UNKNOWN == TEX_FORMAT_UNKNOWN ? uint8_t(COMPARISON_FUNC_ALWAYS) : uint8_t(COMPARISON_FUNC_ALWAYS),
                       color ? color->GetDesc().SampleCount : 1u);
  if (!pass) return false;
  const SkyLight at = SkyLightUnderClouds(hour, weather);
  const float sun = std::max(0.0f, std::sin(at.sun_elevation * 3.14159265f / 180.0f));
  Constants k{};
  for (int i = 0; i < 3; ++i) {
    const float key = std::isfinite(at.key[i]) ? std::clamp(at.key[i], 0.0f, 4.0f) : 1.0f;
    const float sky = std::isfinite(at.sky[i]) ? std::clamp(at.sky[i], 0.0f, 4.0f) : 1.0f;
    k.light[i] = key * sun * 1.8f + sky * 0.9f;
  }
  k.light[3] = 1.0f;
  std::memcpy(k.tscale, t.scale, sizeof(k.tscale));
  std::memcpy(k.toffset, t.offset, sizeof(k.toffset));
  std::memcpy(k.tuv, t.uv, sizeof(k.tuv));
  const TEXTURE_FORMAT f = t.height->GetDesc().Format;
  k.theight[0] = !t.height_unorm ? 0.0f : f == TEX_FORMAT_R16_FLOAT ? 1.0f : f == TEX_FORMAT_R16_SNORM ? 2.0f : 0.0f;
  k.theight[1] = float(std::max(t.height_size, 1u));
  k.theight[3] = 1.0f;
  ITextureView* rtv = color_rtv;
  context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
  context->SetPipelineState(pass->pso);
  pass->srb->GetVariableByName(SHADER_TYPE_VERTEX, "CoastVerts")->Set(mesh_->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE));
  pass->srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_sand")->Set(sand_->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
  pass->srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_sceneDepth")->Set(depth_srv);
  pass->srb->GetVariableByName(SHADER_TYPE_VERTEX, "g_height")->Set(t.height.RawPtr());
  for (uint32_t p = 0; p < t.partition_count && p < t.partitions.size(); ++p) {
    const TerrainFrame::Partition& part = t.partitions[p];
    std::memcpy(k.wvp, part.wvp, sizeof(k.wvp));
    for (int i = 0; i < 3; ++i) k.ndc_scale[i] = part.ndc_scale[i], k.ndc_offset[i] = part.ndc_offset[i];
    void* mapped = nullptr;
    context->MapBuffer(constants_, MAP_WRITE, MAP_FLAG_DISCARD, mapped);
    if (!mapped) continue;
    std::memcpy(mapped, &k, sizeof(k));
    context->UnmapBuffer(constants_, MAP_WRITE);
    context->SetViewports(1, &part.viewport, 0, 0);
    context->SetScissorRects(1, &part.scissor, 0, 0);
    context->CommitShaderResources(pass->srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->Draw(DrawAttribs(vertices_, DRAW_FLAG_VERIFY_ALL));
  }
  context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_NONE);
  static bool said = false;
  if (!said) { said = true; REXLOG_INFO("[native_x_renderer] coast sand: first drawn ({} triangles)", vertices_ / 3); }
  return true;
}
}  // namespace native_x_renderer
