/* port/macos/sound/host_faults_darwin.c: a stand-in for the runtime's signal
   stack setup for sound threads in build.py's programs. See feed in host_output.c
   and tick_thread in mixer.c. Both ignore the result. The loader uses host/stubs.c.
   Here the call returns 0 without setting up or checking an alternate stack. */
#include "../../runtime/host_faults.h"

int PORT_HOST_CALL port_host_fault_stack(void)
{
    return 0;
}
