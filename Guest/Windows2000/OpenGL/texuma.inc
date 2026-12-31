/* Compiled with MesaFX after fxTexValidate in fxsetup.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

/* Predict the two first-fit allocations before either can evict the
 * other. A single larger gap can be divided between the two uploads. */
static GLboolean rs_uma_room(const MemRange *gap, unsigned first, unsigned second)
{
   GLboolean secondFits = !second;
   for (; gap; gap = gap->next) {
      unsigned freeBytes = gap->endAddr - gap->startAddr;
      if (freeBytes >= first) {
         freeBytes -= first;
         first = 0;
      }
      if (freeBytes >= second) secondFits = GL_TRUE;
      if (!first && secondFits) return GL_TRUE;
   }
   return !first && secondFits;
}

#if defined(FX)
GLboolean rs_uma_pair_fits(GLcontext *ctx)
{
   fxMesaContext fx = FX_CONTEXT(ctx);
   unsigned i, bytes[2], remaining;
   tfxTexInfo *ti[2];
   if (!fx->rsUmaBytes || !fx->haveTwoTMUs)
      return GL_TRUE;
   for (i = 0; i < 2; ++i)
      if (!(ctx->Texture.Unit[i]._ReallyEnabled & (TEXTURE_1D_BIT|TEXTURE_2D_BIT)))
         return GL_TRUE;

   /* Both MesaFX multitexture paths assign unit 1 to TMU0.
    * fxTMMoveInTM allocates both copies even for a shared object. */
   remaining = fx->rsUmaBytes;
   for (i = 0; i < 2; ++i) {
      struct gl_texture_object *obj = ctx->Texture.Unit[1 - i]._Current;
      if (!obj || !obj->Image[0][0] || !(ti[i] = fxTMGetTexInfo(obj)))
         return GL_FALSE;
   }
   if (ti[0]->isInTM && ti[1]->isInTM &&
       (ti[0]->whichTMU == FX_TMU0 || ti[0]->whichTMU == FX_TMU_BOTH) &&
       (ti[1]->whichTMU == FX_TMU1 || ti[1]->whichTMU == FX_TMU_BOTH))
      return GL_TRUE;

   for (i = 0; i < 2; ++i) {
      fxTexValidate(ctx, ctx->Texture.Unit[1 - i]._Current);
      bytes[i] = grTexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &ti[i]->info);
      if (!bytes[i] || bytes[i] > remaining) return GL_FALSE;
      remaining -= bytes[i];
   }
   /* Release the same wrong-unit bindings as fxSetupDoubleTMU.
    * A single copy cannot be left resident when upgrading to BOTH. */
   for (i = 0; i < 2; ++i) {
      if (ti[i]->isInTM && ti[i]->whichTMU != FX_TMU_BOTH &&
          (ti[i]->whichTMU != i || ti[0] == ti[1]))
         fxTMMoveOutTM(fx, ti[i]->tObj);
   }
   while (!rs_uma_room(fx->tmFree[FX_TMU0], ti[0]->isInTM ? 0 : bytes[0],
                       ti[1]->isInTM ? 0 : bytes[1]))
      if (!rs_uma_evict(fx)) return GL_FALSE;
   return GL_TRUE;
}
#endif
