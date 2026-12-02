#pragma once

// Non-blocking Serial command handler on the M7 for simulating sensors and
// testing rules / overrides before the physical PIR, light and button hardware is wired.
// Commands:
//   sim motion <room> <0|1>
//   sim light <room> <lux>
//   sim button <room> <id>
//   sim override clear
//   sim help
namespace serialsim {

void loop();

}  // namespace serialsim
