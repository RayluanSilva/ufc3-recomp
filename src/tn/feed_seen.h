// ufc3 port of wwe2k14 feed_seen.h: only the empty macros (the coverage tooling of 2K14 is not ported). The guest-read
// helpers of the D3D layer headers keep their WWE_FEED_LOC_PARAM / WWE_FEED_NOTE spelling; here they expand to nothing.
#pragma once

#define WWE_FEED_LOC_PARAM
#define WWE_FEED_LOC_ARG
#define WWE_FEED_NOTE(a, w) ((void)0)
#define WWE_FEED_NOINLINE
