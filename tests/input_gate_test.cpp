#include "ui/input_gate.hpp"
#include <cstdio>
using hm2coop::ui::InputGate;
int main() {
    InputGate gate;
    if (!gate.forward(65, true, false) || !gate.forward(65, true, false)) return 1;
    if (!gate.release(65) || gate.release(65)) return 2;
    if (gate.forward(65, false, false)) return 3;
    if (gate.forward(66, true, true) || gate.forward(66, false, false)) return 4;
    if (!gate.forward(67, true, false) || !gate.forward(67, false, true)) return 5;
    if (gate.forward(256, true, false)) return 6;
    if (!gate.forward(65, true, false) || !gate.forward(65, false, false)) return 7;
    hm2coop::ui::SessionStartEdge start;
    if (start.update(false) || !start.update(true) || start.update(true)) return 8;
    if (start.update(false) || !start.update(true)) return 9;
    std::puts("Input gate: PASS (repeat, capture, focus release, unmatched up, reopen)");
}
