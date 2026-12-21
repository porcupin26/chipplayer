#ifndef _UADE_LOGGING_H_
#define _UADE_LOGGING_H_

#include "sysdeps.h"
#include "uae_ctx.h"

void uade_logging_flush(struct uae_ctx *ctx);
void uade_logging_str(const char *s, struct uae_ctx *ctx);

/* PaulaReaper change: tells the host what Paula does */
static inline void uade_embed_paula_at(struct uae_ctx *ctx, unsigned long cycle, int channel, enum uade_embed_event what, uae_u32 a, uae_u32 b)
{
    ctx->host->paula(ctx->host->user, cycle, channel, what, a, b);
}
static inline void uade_embed_paula(struct uae_ctx *ctx, int channel, enum uade_embed_event what, uae_u32 a, uae_u32 b)
{
    ctx->host->paula(ctx->host->user, ctx->custom.cycles, channel, what, a, b);
}

#endif
