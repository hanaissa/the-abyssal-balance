#include "StateMachine.h"

int main(void) {
    StateMachine machine;
    state_machine_init(&machine);
    state_machine_start(&machine);

    while (true) {
        state_machine_poll(&machine);
    }
}
