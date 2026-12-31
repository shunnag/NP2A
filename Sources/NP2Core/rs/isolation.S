// Keep one native input in the RS target's relocatable link. With only
// bitcode inputs, ld -r can emit another bitcode file and leave hidden
// definitions (including weak ones) for the final two-core application
// link. Finish LTO and localize them here, before either core sees the
// other. No instructions, data or symbols are needed.
// Checked by Scripts/check-core-isolation.
#ifdef __APPLE__
    .text
    .subsections_via_symbols
#endif
