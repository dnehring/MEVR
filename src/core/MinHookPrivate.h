// SPDX-License-Identifier: MIT
#pragma once

// core/Hook's own MinHook (CMake target mevr-minhook-private): the same sources as mevr-minhook (third_party/minhook,
// BSD-2, with our NtGetNextThread patch), compiled again with every external name renamed, so a DLL that links both
// has two MinHook instances. Why (2026-12-05, research/33 "Hooks and start-up"): the mod's hooks went through the
// loader's SPI, and under ME3Tweaks' LEBinkProxy that is its own MinHook, which snapshots every thread on the PC per
// hook (60-125 ms each, about 2 s of stalls at start-up). In the host, mevr-minhook is Halcyon's instance too, and one
// instance can't hook a target twice, so core/Hook needs an instance of its own; each DLL (host, mod) gets one.
//
// This header is force-included into the library's C files (/FI) and included by core/Hook.cpp before <MinHook.h>.
// tools/check-minhook-private.py (ctest mevr-minhook-private) fails if the library exports a name without the prefix.

#define MH_Initialize mevr_private_MH_Initialize
#define MH_Uninitialize mevr_private_MH_Uninitialize
#define MH_CreateHook mevr_private_MH_CreateHook
#define MH_CreateHookApi mevr_private_MH_CreateHookApi
#define MH_CreateHookApiEx mevr_private_MH_CreateHookApiEx
#define MH_RemoveHook mevr_private_MH_RemoveHook
#define MH_EnableHook mevr_private_MH_EnableHook
#define MH_DisableHook mevr_private_MH_DisableHook
#define MH_QueueEnableHook mevr_private_MH_QueueEnableHook
#define MH_QueueDisableHook mevr_private_MH_QueueDisableHook
#define MH_ApplyQueued mevr_private_MH_ApplyQueued
#define MH_StatusToString mevr_private_MH_StatusToString
#define InitializeBuffer mevr_private_InitializeBuffer
#define UninitializeBuffer mevr_private_UninitializeBuffer
#define AllocateBuffer mevr_private_AllocateBuffer
#define FreeBuffer mevr_private_FreeBuffer
#define IsExecutableAddress mevr_private_IsExecutableAddress
#define CreateTrampolineFunction mevr_private_CreateTrampolineFunction
#define hde64_disasm mevr_private_hde64_disasm
#define hde64_table mevr_private_hde64_table
