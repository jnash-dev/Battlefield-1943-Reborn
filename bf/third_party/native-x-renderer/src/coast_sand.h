// NativeXRenderer - sand painted along a custom map's coast.
// Our own mesh and texture, so the beach is not limited to the base level's
// mask footprint or the 16 m patch grid (as the Christmas ice is not).
#pragma once
#include <cstdint>
#include <map>
#include <tuple>
#include "Buffer.h"
#include "DeviceContext.h"
#include "PipelineState.h"
#include "RefCntAutoPtr.hpp"
#include "RenderDevice.h"
#include "ShaderResourceBinding.h"
#include "Texture.h"
#include "TextureView.h"
namespace native_x_renderer {
struct TerrainFrame;
bool CoastSandOn();
class CoastSand {
 public:
  bool Draw(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context, const TerrainFrame& view, double hour,
            float weather, Diligent::ITextureView* shadow, const float cascades[3][3][4],
            Diligent::ITextureView* color_rtv, Diligent::ITextureView* depth_srv);
 private:
  struct Pass {
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb;
  };
  bool Start(Diligent::IRenderDevice* device);
  bool Load(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context);
  Pass* GetPass(Diligent::TEXTURE_FORMAT color, Diligent::TEXTURE_FORMAT depth, uint8_t depth_func, uint32_t samples);
  bool tried_ = false, ready_ = false;
  Diligent::IRenderDevice* device_ = nullptr;
  Diligent::RefCntAutoPtr<Diligent::IShader> vs_, ps_;
  Diligent::RefCntAutoPtr<Diligent::IBuffer> constants_, mesh_;
  Diligent::RefCntAutoPtr<Diligent::ITexture> sand_;
  uint32_t vertices_ = 0;
  std::map<std::tuple<int, int, int, int>, Pass> passes_;
};
}  // namespace native_x_renderer
