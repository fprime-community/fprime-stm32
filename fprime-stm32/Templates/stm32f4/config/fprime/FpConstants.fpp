# ======================================================================
# FPP file for configuration of various F Prime framework constants
# ======================================================================

# ---------------------------------------------------------------------
# Buffer sizes
# ---------------------------------------------------------------------

@ When dumping the contents of the registry, this specifies the size of the buffer used to store object names.
@ Should be >= FW_OBJ_NAME_BUFFER_SIZE.
constant FW_OBJ_SIMPLE_REG_BUFF_SIZE = 48

@ Specifies the size of the string holding the queue name for queues
constant FW_QUEUE_NAME_BUFFER_SIZE = 20

@ Specifies the size of the string holding the task name for active components and tasks
constant FW_TASK_NAME_BUFFER_SIZE = 20

@ Specifies the size of the buffer that contains a communications packet
@ Must stay small enough that ComCfg.fpp's TmFrameFixedSize override (224) still
@ satisfies Svc::ComAggregator::MIN_NON_SPANNING_AGGREGATION_SIZE -- see that
@ file's own comment for the derivation. 200 leaves 3 bytes of margin; raising
@ this without also raising TmFrameFixedSize fails FW_ASSERT in
@ ComAggregator::configure() at boot, not at build time.
constant FW_COM_BUFFER_MAX_SIZE = 200

@ Specifies the size of the buffer attached to state machine signals
constant FW_SM_SIGNAL_BUFFER_MAX_SIZE = 32

@ Specifies the size of the buffer that contains the serialized command arguments
constant FW_CMD_ARG_BUFFER_MAX_SIZE = FW_COM_BUFFER_MAX_SIZE - sizeof(FwOpcodeType) - sizeof(FwPacketDescriptorType)

@ Specifies the maximum size of a string in a command argument
constant FW_CMD_STRING_MAX_SIZE = 16

@ Specifies the size of the buffer that contains the serialized log arguments
constant FW_LOG_BUFFER_MAX_SIZE = FW_COM_BUFFER_MAX_SIZE - sizeof(FwEventIdType) - sizeof(FwPacketDescriptorType)

@ Specifies the maximum size of a string in a log event
@ Note: This constant truncates file names in assertion failure event reports
constant FW_LOG_STRING_MAX_SIZE = 48

@ Maximum serialized telemetry value size for this deployment; 96 bytes covers the largest current channel value with margin.
constant FW_TLM_BUFFER_MAX_SIZE = 96

@ Specifies the size of the buffer that contains the serialized telemetry value
constant FW_STATEMENT_ARG_BUFFER_MAX_SIZE = FW_CMD_ARG_BUFFER_MAX_SIZE

@ Specifies the maximum size of a string in a telemetry channel
constant FW_TLM_STRING_MAX_SIZE = 16

@ Specifies the size of the buffer that contains the serialized parameter value
constant FW_PARAM_BUFFER_MAX_SIZE = FW_COM_BUFFER_MAX_SIZE - sizeof(FwPrmIdType) - sizeof(FwPacketDescriptorType)

@ Specifies the maximum size of a string in a parameter
constant FW_PARAM_STRING_MAX_SIZE = 16

@ Specifies the maximum size of a file downlink chunk
@ Held to the same value as FW_COM_BUFFER_MAX_SIZE -- see that constant's
@ comment; MIN_NON_SPANNING_AGGREGATION_SIZE takes the max of the two.
constant FW_FILE_BUFFER_MAX_SIZE = 200

@ Specifies the maximum size of a string in an interface call
constant FW_INTERNAL_INTERFACE_STRING_MAX_SIZE = 24

@ Defines the size of the text log string buffer. Should be large enough for format string and arguments
constant FW_LOG_TEXT_BUFFER_SIZE = 40

@ Configuration for Fw::String
@ Note: FPrimeBasicTypes.hpp needs to be updated to sync enum
constant FW_FIXED_LENGTH_STRING_SIZE = 48

# ---------------------------------------------------------------------
# Other constants
# ---------------------------------------------------------------------

@ For the simple object registry provided with the framework, this specifies how many objects the registry will store.
constant FW_OBJ_SIMPLE_REG_ENTRIES = 24

@ For the simple queue registry provided with the framework, this specifies how many queues the registry will store.
constant FW_QUEUE_SIMPLE_QUEUE_ENTRIES = 16

@ Maximum number of cascading FW_ASSERT check failures before forcing a system assert
constant FW_ASSERT_COUNT_MAX = 10

@ Don't care value for time contexts in sequences
constant FW_CONTEXT_DONT_CARE = 0xFF

@ Value encoded during serialization for boolean true
dictionary constant FW_SERIALIZE_TRUE_VALUE = 0xFF

@ Value encoded during serialization for boolean false
dictionary constant FW_SERIALIZE_FALSE_VALUE = 0x00
