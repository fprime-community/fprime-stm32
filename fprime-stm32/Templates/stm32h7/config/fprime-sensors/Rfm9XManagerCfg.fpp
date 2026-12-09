module Rfm9X {
    module ManagerCfg {
        @ This project's installed radio is the Adafruit RFM9X/RFM95W 900 MHz
        @ variant. Overriding the library's generic 434 MHz default here applies
        @ to every deployment in this project.
        constant DEFAULT_FREQUENCY_HZ = 915000000

        @ Bound on time spent waiting for TxDone after requesting TX mode, in
        @ milliseconds. LoRa time-on-air grows sharply with spreading factor
        @ and shrinks with bandwidth (datasheet section 4.1.1); this default
        @ comfortably covers this project's SF7/BW125kHz profile for a
        @ 255-byte payload.
        constant TX_DONE_TIMEOUT_MS = 5000

        @ After a completed uplink packet, defer downlink this many
        @ milliseconds -- an RX-priority lease for the half-duplex link.
        constant RX_TX_HOLDOFF_MS = 500

        @ Quiet time between consecutive local transmits, in milliseconds.
        constant TX_TX_HOLDOFF_MS = 500

        @ Upper bound on time a pending downlink may remain blocked by the
        @ RX-priority lease, in milliseconds.
        constant RX_HOLDOFF_STARVATION_MS = 2 * RX_TX_HOLDOFF_MS

        @ This deployment wires resetGpio to a dedicated NRESET line (PK2),
        @ not a power-enable/load-switch GPIO, so these keep the SX127x
        @ datasheet-derived defaults (section 7.2.2). A deployment using a
        @ power-enable GPIO instead should override RESET_SETTLE_MS to its
        @ own worst-case power-on time.
        constant RESET_HOLD_MS = 1
        constant RESET_SETTLE_MS = 6

        @ 255 bytes keeps full single-packet headroom; this project's GDS/
        @ ground-station traffic isn't bounded to a smaller fixed size.
        constant MAX_PAYLOAD_LENGTH = 255

        @ This file is build-global (F Prime configuration overrides match by
        @ file name across the whole CMake configure), so this depth applies to
        @ both deployments, which wire comStatusOut differently:
        @   - ReferenceDeployment leaves Rfm9X.comStatusOut unwired -- the radio
        @     goes straight to radioTest, bypassing the framing stack
        @     (ReferenceDeployment/Top/topology.fpp:147-157). There is no
        @     ComQueue retry path, so Rfm9XManager::usesLocalTxHold() is active
        @     and this queue genuinely holds frames.
        @   - RadioReference wires Rfm9X.comStatusOut into the framing
        @     subtopology's comStatusIn (RadioReference/Top/topology.fpp:90),
        @     because the radio is that deployment's Svc.Com adapter. Back
        @     pressure reaches ComQueue there, so the local TX hold is not the
        @     mechanism carrying pending frames.
        @ Keep the library default: it must satisfy the deployment that relies
        @ on local hold, and it is harmless for the one that does not.
        constant PENDING_TX_DEPTH = 8
    }
}
