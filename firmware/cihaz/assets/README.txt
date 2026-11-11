Telifli şarkı, repoya girmez; tone_clips.h bundan üretildi (ffmpeg komutu):
ffmpeg -i dogumgunu-sarki.mp3 -ac 1 -ar 16000 -af "afade=t=in:d=0.02,areverse,afade=t=in:d=0.4,areverse" -f s16le raw.pcm
Sonra raw.pcm RMS 4800'e ölçeklenip CLIP_SARKI dizisi olarak tone_clips.h'a yazıldı (int16 mono 16 kHz, 212132 örnek, 13,26 sn).
