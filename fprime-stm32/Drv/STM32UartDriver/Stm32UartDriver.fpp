module Stm32 {

  passive component Stm32UartDriver {

    # ----------------------------------------------------------------------
    # General ports
    # ----------------------------------------------------------------------

    import Drv.ByteStreamDriver

    # ----------------------------------------------------------------------
    # Asynchronous send, for clients that need flow control
    #
    # Named as in Drv.AsyncByteStreamDriver, which cannot be imported next to
    # Drv.ByteStreamDriver because of duplicate port names
    # ----------------------------------------------------------------------

    @ Asynchronous counterpart of send. The buffer is held until the TX ring has room for it.
    @ Only one buffer may be outstanding at a time
    guarded input port sendAsync: Fw.BufferSend

    @ Returns ownership of a sendAsync buffer with its status. Invoked from poll()
    output port sendAsyncReturn: Drv.ByteStreamData

    @ Allocation port used for allocating memory in the receive task
    output port allocate: Fw.BufferGet

    @ Deallocation of allocated buffers
    output port deallocate: Fw.BufferSend

    @ The rate group input for sending telemetry
    sync input port run: Svc.Sched

    # ----------------------------------------------------------------------
    # Special ports
    # ----------------------------------------------------------------------

    event port Log

    telemetry port Tlm

    text event port LogText

    time get port Time

    # ----------------------------------------------------------------------
    # Events
    # ----------------------------------------------------------------------

    include "Events.fppi"

    # ----------------------------------------------------------------------
    # Telemetry
    # ----------------------------------------------------------------------

    include "Telemetry.fppi"

  }

}
