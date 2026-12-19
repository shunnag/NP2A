# sound/oplgeng.c: calcratechannel() reads 4 bytes past the end of oplcfg

**Seen at:** 5939e0c (rev.22-271), macOS arm64, AddressSanitizer.

```
ERROR: AddressSanitizer: global-buffer-overflow
READ of size 4
    #0 calcratechannel oplgeng.c:71
    #1 oplgen_getpcm oplgeng.c:253
    #2 streamprepare sound.c:62
    #3 sound_sync sound.c:373
    #4 pccore_exec pccore.c:2019
is located 4 bytes after global variable 'oplcfg' defined in sound/oplgenc.c of size 45072
```

Line 71 is `CALCENV(envout, ch, 0)`, whose last statement indexes `oplcfg.envcurve[env_cnt >> ENV_BITS]`.

## How to reproduce

PC-9801-118 (sound ID 0x08), OPL3 port 1488h/1489h, channel 1 as a sustained sine:

    20=01 23=21  40=3F 43=00  60=F0 63=F0  80=0F 83=0F  E0=00 E3=00  C0=30  A0=8F B0=36

then let the sound run for about a second. (With USE_MAME this board should not be running oplgen at all, see the report on opl3_bind(); the Sound Orchestra boards use the same generator on purpose.)

## Cause and local fix

In `EM_DECAY2` the last increment can push `env_cnt` past `EC_OFF`.
The hold branch froze that count. Every subsequent sample continued
to use the overshoot as an index into `envcurve`. NP2A patch 0005 keeps
the sustain hold in `EM_DECAY1` and lets the normal end-of-envelope
branch cap the count and clear the playing bit in `EM_DECAY2`.
The Sound Orchestra regression tests cover this generator with a
decaying modulator and a held carrier under AddressSanitizer.
