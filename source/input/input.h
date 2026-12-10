#pragma once
#include <glm/glm.hpp>

union SDL_Event;

namespace caldera {

// One frame of camera controls. Bindings live in input.cpp.
struct CameraInput {
  // Mouse delta in pixels while RMB is held. SDL axes: +x right, +y down.
  glm::vec2 look{0.0f};
  // Each axis is -1, 0 or +1: x = D - A, y = Shift - Ctrl, z = W - S.
  glm::vec3 move{0.0f};
  float roll{0.0f};   // E - Q: -1, 0 or +1
  float wheel{0.0f};  // wheel ticks, + away from the user
};

class Input {
 public:
  // Feed only the events the UI didn't capture.
  void processEvent(const SDL_Event& event);
  // Returns this frame's input and clears the accumulated mouse deltas.
  CameraInput consumeCameraInput(bool keyboard_captured_by_ui);

  // True while RMB mouse-look holds the cursor in relative mode.
  bool isLooking() const { return looking_; }

 private:
  glm::vec2 look_{0.0f};
  float wheel_{0.0f};
  bool looking_{false};
};

}  // namespace caldera
