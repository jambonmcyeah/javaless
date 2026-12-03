#pragma once

#include "backend/android17/os/parcel/framework_layouts.hpp"

// Small invented readers for transport/integration tests. They intentionally
// differ from any pinned framework schema; they are not device evidence.
inline backend::android17::os::detail::FrameworkLayouts TestFrameworkLayouts() {
  using backend::android17::os::detail::parcel_program::Instruction;
  using backend::android17::os::detail::parcel_program::Op;
  backend::android17::os::detail::FrameworkLayouts layouts;
  layouts.application_info.name = backend::android17::os::detail::kApplicationInfoLayoutName;
  layouts.application_info.register_count = 2;
  Instruction app_number;
  app_number.op = Op::ReadI32;
  app_number.field = "ApplicationInfo.syntheticNumber";
  Instruction app_name;
  app_name.op = Op::ReadString8;
  app_name.dst = 1;
  app_name.field = "ApplicationInfo.syntheticName";
  Instruction app_boolean;
  app_boolean.op = Op::ReadBoolean;
  app_boolean.field = "ApplicationInfo.syntheticEnabled";
  layouts.application_info.instructions = {app_number, app_name, app_boolean, Instruction{}};
  layouts.configuration.name = backend::android17::os::detail::kConfigurationLayoutName;
  layouts.configuration.register_count = 2;
  Instruction config_number;
  config_number.op = Op::ReadI32;
  config_number.field = "Configuration.syntheticNumber";
  Instruction config_bounds;
  config_bounds.op = Op::ReadRect;
  config_bounds.dst = 1;
  config_bounds.flags = backend::android17::os::detail::parcel_program::kCaptureRect;
  config_bounds.field = "WindowConfiguration.mBounds";
  Instruction config_boolean;
  config_boolean.op = Op::ReadBoolean;
  config_boolean.field = "Configuration.syntheticEnabled";
  layouts.configuration.instructions = {config_number, config_bounds, config_boolean, Instruction{}};
  return layouts;
}
