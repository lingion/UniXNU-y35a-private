# Adreno 306 offline GLD bridge

The bridge and the GLD shim operate on host RAM. Hardware submission remains
disabled until a separately verified kernel channel supplies the required
gates. They expose no IOAcceleratorES service and perform no MMIO writes.

Compile with this directory and `../QcomGpuA306` on the include path. Link the
bridge, `y35a_a306_userclient_core_v1.c`, and the shim together. The bridge
implements 23 GLD slots, so compile the shim with the following symbols renamed
using `-Dname=y35a_shim_name`. This preserves the shim's private implementations
and its export table without duplicate public definitions.

```text
gldGetVersion gldCreateDevice gldDestroyDevice gldGetDeviceString gldGetError
gldCreateContext gldDestroyContext gldCreateBuffer gldDestroyBuffer
gldCreateTexture gldDestroyTexture gldCreateFramebuffer gldDestroyFramebuffer
gldCreateFence gldSetFenceOnContext gldWaitForFenceOnContext gldGetFenceStatus
gldDestroyFence gldFlushContext gldFinishContext gldWaitForContext
gldPresentFramebufferData gldClearFramebufferData
```

The contract and shim prerequisites retain the byte content of the verified
v138 snapshot used by the v141 P1/P2/P3 host suites. The 129 slot order remains
unchanged. This directory is an offline prototype and is not added to the
kernel GPU archive.
