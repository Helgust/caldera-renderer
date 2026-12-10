#include "input/input.h"

#include <SDL3/SDL.h>

namespace caldera {

void Input::processEvent(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      if (event.button.button == SDL_BUTTON_RIGHT) {
        looking_ = event.button.down;
        SDL_SetWindowRelativeMouseMode(
          SDL_GetWindowFromID(event.button.windowID), looking_);
      }
      break;
    case SDL_EVENT_MOUSE_MOTION:
      if (looking_)
        look_ += glm::vec2{event.motion.xrel, event.motion.yrel};
      break;
    case SDL_EVENT_MOUSE_WHEEL:
      wheel_ += event.wheel.y;
      break;
    default:
      break;
  }
}

CameraInput Input::consumeCameraInput(bool keyboard_captured_by_ui) {
  CameraInput result{.look = look_, .wheel = wheel_};
  look_ = glm::vec2{0.0f};
  wheel_ = 0.0f;
  if (keyboard_captured_by_ui)
    return result;

  const bool* keys = SDL_GetKeyboardState(nullptr);
  auto axis = [&](SDL_Scancode positive, SDL_Scancode negative) {
    return static_cast<float>(keys[positive]) -
           static_cast<float>(keys[negative]);
  };
  result.move = {axis(SDL_SCANCODE_D, SDL_SCANCODE_A),
                 axis(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_LCTRL),
                 axis(SDL_SCANCODE_W, SDL_SCANCODE_S)};
  result.roll = axis(SDL_SCANCODE_E, SDL_SCANCODE_Q);
  return result;
}

}  // namespace caldera
