#pragma once
namespace grid_upscale {
void init();void shutdown();int mode();void set_mode(int);int state();unsigned input_width();unsigned input_height();unsigned output_width();unsigned output_height();unsigned evaluated();bool needs_restart();
}
