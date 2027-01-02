# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# X.Org's driver for monitors that don't exist, which here also takes scaled and
# turned ones: it claims to do them itself, as there is nobody to see it.
{ xf86-video-dummy }:
xf86-video-dummy.overrideAttrs (old: {
  postPatch = (old.postPatch or "") + ''
    substituteInPlace src/dummy_driver.c \
      --replace-fail 'static const xf86CrtcFuncsRec DUMMYCrtcFuncs = {' \
        'static PixmapPtr dummy_shadow_create(xf86CrtcPtr c, void *d, int w, int h) { return NULL; }
    static const xf86CrtcFuncsRec DUMMYCrtcFuncs = {' \
      --replace-fail '.shadow_create = NULL,' '.shadow_create = dummy_shadow_create,' \
      --replace-fail 'dPtr->paCrtcs[i]->driver_private = (void *)(uintptr_t)i;' \
        'dPtr->paCrtcs[i]->driver_private = (void *)(uintptr_t)i;
        dPtr->paCrtcs[i]->driverIsPerformingTransform = XF86DriverTransformOutput;'
  '';
})
