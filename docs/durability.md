# Durability and observable journal gaps

A transaction is acknowledged only after its complete journal record has been
flushed. Under the supported filesystem durability model, a crash cannot remove
or alter data whose flush completed successfully. Recovery checks record and
segment continuity where surviving files provide evidence of a gap, and fails
closed on observable corruption except for the specified torn tail of the newest
segment.

There is no independently persisted commit frontier. If an entire suffix of
previously synchronized journal data disappears and no later record or metadata
survives, the on-disk state cannot distinguish this from a suffix that was never
written. Detecting arbitrary loss of synchronized data is outside the supported
filesystem model. This clarifies the Stage 01 suffix-detection requirement; it
does not weaken the guarantee for crashes on a filesystem that honors flushes.
