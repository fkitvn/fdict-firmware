# sanoTTS (Ampixa) trong FDict

- `snt_tiny.c`, `include/snt_tiny.h`: runtime "tiny" cua sanoTTS, **MIT License** (LICENSE.MIT, (c) 2026 Ampixa).
  Nguon: https://github.com/Ampixa/sanoTTS (commit fda16d2), `mcu/src/snt_tiny.c`, `mcu/include/snt_tiny.h` - khong sua.
- `models/en-hfc-26k/tiny_f16.bin` (53,254 B, sha256 66976709c89539ae4420beb34b613943cee1fdfbfddc1deb7b7376daa3977b4e)
  va `piper-phoneme-config.json`: giong en-hfc-26k (du lieu hfc_female). Repo sanoTTS va model tren Hugging Face
  (https://huggingface.co/ampixa/sanoTTS) gan nhan **GPL-3.0-or-later**; tac gia ghi: dung thuong mai / hoi giay phep
  lien he Ampixa Labs (ashish@ampixa.com, https://ampixa.com). **Can xac nhan giay phep truoc khi phat hanh ban thuong mai.**
- `snt_tiny_model.c`, `include/snt_tiny_model.h`, `CMakeLists.txt`: cua FDict.
