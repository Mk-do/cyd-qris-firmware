#include "MediaManager.h"

#include <LittleFS.h>

namespace {

constexpr uint32_t MAX_GIF_FILE_BYTES = 320UL * 1024UL;
constexpr uint32_t MAX_WAV_FILE_BYTES = 80UL * 1024UL;
constexpr uint16_t MAX_GIF_WIDTH = 320;
constexpr uint16_t MAX_GIF_HEIGHT = 84;
constexpr uint32_t WAV_SAMPLE_RATE = 8000;

uint16_t readLittleEndian16(const uint8_t* bytes) {
  return static_cast<uint16_t>(bytes[0]) |
         (static_cast<uint16_t>(bytes[1]) << 8);
}

uint32_t readLittleEndian32(const uint8_t* bytes) {
  return static_cast<uint32_t>(bytes[0]) |
         (static_cast<uint32_t>(bytes[1]) << 8) |
         (static_cast<uint32_t>(bytes[2]) << 16) |
         (static_cast<uint32_t>(bytes[3]) << 24);
}

bool parseSlot(WebServer& server, bool allowDefault, int& slot) {
  if (!server.hasArg("slot")) return false;
  const String value = server.arg("slot");
  if (allowDefault && value == "-1") {
    slot = -1;
    return true;
  }
  if (value.isEmpty()) return false;

  int parsed = 0;
  for (size_t i = 0; i < value.length(); ++i) {
    const char digit = value[i];
    if (digit < '0' || digit > '9') return false;
    parsed = parsed * 10 + digit - '0';
    if (parsed >= MediaManager::SLOT_COUNT) return false;
  }
  slot = parsed;
  return true;
}

String escapeJson(const String& input) {
  String escaped;
  escaped.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); ++i) {
    const char c = input[i];
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (c >= 0x20) {
      escaped += c;
    }
  }
  return escaped;
}

}  // namespace

MediaManager::MediaManager(Preferences& preferences, WebServer& server,
                           uint32_t& lastActivityAt)
    : preferences_(preferences), server_(server), lastActivityAt_(lastActivityAt) {}

void MediaManager::begin(bool filesystemReady) {
  filesystemReady_ = filesystemReady;
  const char* temporaryPath = "/media-upload.tmp";
  if (filesystemReady_ && LittleFS.exists(temporaryPath) &&
      !LittleFS.remove(temporaryPath)) {
    Serial.println("Unable to remove an interrupted media upload.");
  }
}

void MediaManager::loadSettings() {
  activeGifSlot_ = preferences_.getChar("gifSlot", -1);
  activeWavSlot_ = preferences_.getChar("wavSlot", -1);
  if (!filesystemReady_) {
    activeGifSlot_ = -1;
    activeWavSlot_ = -1;
    return;
  }
  if (activeGifSlot_ < -1 || activeGifSlot_ >= SLOT_COUNT ||
      (activeGifSlot_ >= 0 &&
       !LittleFS.exists(slotPath(MediaUploadKind::Gif, activeGifSlot_).c_str()))) {
    activeGifSlot_ = -1;
    preferences_.putChar("gifSlot", -1);
  }
  if (activeWavSlot_ < -1 || activeWavSlot_ >= SLOT_COUNT ||
      (activeWavSlot_ >= 0 &&
       !LittleFS.exists(slotPath(MediaUploadKind::Wav, activeWavSlot_).c_str()))) {
    activeWavSlot_ = -1;
    preferences_.putChar("wavSlot", -1);
  }
}

String MediaManager::slotPath(MediaUploadKind kind, int8_t slot) const {
  if (slot < 0 || slot >= SLOT_COUNT || kind == MediaUploadKind::None) return "";
  const bool gif = kind == MediaUploadKind::Gif;
  return String(gif ? "/animation" : "/sound") + String(slot) +
         (gif ? ".gif" : ".wav");
}

String MediaManager::gifPath(int8_t slot) const {
  return slotPath(MediaUploadKind::Gif, slot);
}

String MediaManager::wavPath(int8_t slot) const {
  return slotPath(MediaUploadKind::Wav, slot);
}

String MediaManager::nameKey(MediaUploadKind kind, int8_t slot) const {
  return String(kind == MediaUploadKind::Gif ? "gifName" : "wavName") +
         String(slot);
}

bool MediaManager::validGif(File& file) const {
  if (file.size() < 13 || file.size() > MAX_GIF_FILE_BYTES || !file.seek(0)) {
    return false;
  }
  uint8_t header[10];
  if (file.read(header, sizeof(header)) != sizeof(header) ||
      (memcmp(header, "GIF87a", 6) != 0 &&
       memcmp(header, "GIF89a", 6) != 0)) {
    return false;
  }
  const uint16_t width = readLittleEndian16(header + 6);
  const uint16_t height = readLittleEndian16(header + 8);
  return width > 0 && width <= MAX_GIF_WIDTH && height > 0 &&
         height <= MAX_GIF_HEIGHT;
}

bool MediaManager::validWav(File& file) const {
  if (file.size() <= 44 || file.size() > MAX_WAV_FILE_BYTES || !file.seek(0)) {
    return false;
  }
  uint8_t header[44];
  if (file.read(header, sizeof(header)) != sizeof(header)) return false;
  return memcmp(header, "RIFF", 4) == 0 &&
         memcmp(header + 8, "WAVE", 4) == 0 &&
         memcmp(header + 12, "fmt ", 4) == 0 &&
         readLittleEndian32(header + 16) == 16 &&
         readLittleEndian16(header + 20) == 1 &&
         readLittleEndian16(header + 22) == 1 &&
         readLittleEndian32(header + 24) == WAV_SAMPLE_RATE &&
         readLittleEndian32(header + 28) == WAV_SAMPLE_RATE &&
         readLittleEndian16(header + 32) == 1 &&
         readLittleEndian16(header + 34) == 8 &&
         memcmp(header + 36, "data", 4) == 0 &&
         readLittleEndian32(header + 40) == file.size() - 44;
}

bool MediaManager::replaceFile(const String& temporaryPath,
                               const String& targetPath) {
  const String backupPath = targetPath + ".bak";
  if (LittleFS.exists(backupPath.c_str()) &&
      !LittleFS.remove(backupPath.c_str())) {
    return false;
  }
  const bool hadOriginal = LittleFS.exists(targetPath.c_str());
  if (hadOriginal &&
      !LittleFS.rename(targetPath.c_str(), backupPath.c_str())) {
    return false;
  }
  if (!LittleFS.rename(temporaryPath.c_str(), targetPath.c_str())) {
    if (hadOriginal) LittleFS.rename(backupPath.c_str(), targetPath.c_str());
    return false;
  }
  if (hadOriginal) LittleFS.remove(backupPath.c_str());
  return true;
}

void MediaManager::handleUpload(MediaUploadKind kind) {
  lastActivityAt_ = millis();
  HTTPUpload& upload = server_.upload();
  if (upload.status == UPLOAD_FILE_START) {
    uploadBytes_ = 0;
    uploadSlot_ = -1;
    uploadFailed_ = !filesystemReady_;
    uploadError_ = filesystemReady_ ? "" : "Penyimpanan media belum siap.";
    uploadLimit_ =
        kind == MediaUploadKind::Gif ? MAX_GIF_FILE_BYTES : MAX_WAV_FILE_BYTES;
    if (!uploadFailed_) {
      for (int8_t slot = 0; slot < SLOT_COUNT; ++slot) {
        const String candidate = slotPath(kind, slot);
        if (!LittleFS.exists(candidate.c_str())) {
          uploadSlot_ = slot;
          uploadTargetPath_ = candidate;
          break;
        }
      }
    }
    if (uploadSlot_ < 0) {
      uploadFailed_ = true;
      uploadError_ =
          "Tidak ada slot kosong. Hapus media lama sebelum mengunggah lagi.";
    }
    uploadTempPath_ = "/media-upload.tmp";
    uploadName_ = String(upload.filename);
    const int slash = max(uploadName_.lastIndexOf('/'),
                          uploadName_.lastIndexOf('\\'));
    if (slash >= 0) uploadName_.remove(0, slash + 1);
    uploadName_.trim();
    if (uploadName_.isEmpty()) {
      uploadName_ = kind == MediaUploadKind::Gif ? "animasi.gif" : "suara.wav";
    }
    if (uploadName_.length() > 48) uploadName_.remove(48);
    if (!uploadFailed_) {
      if (LittleFS.exists(uploadTempPath_.c_str())) {
        LittleFS.remove(uploadTempPath_.c_str());
      }
      uploadFile_ = LittleFS.open(uploadTempPath_.c_str(), "w");
      if (!uploadFile_) {
        uploadFailed_ = true;
        uploadError_ = "Tidak bisa membuat file sementara.";
      }
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (uploadFailed_) return;
    if (upload.currentSize > uploadLimit_ - uploadBytes_) {
      uploadFailed_ = true;
      uploadError_ = "File melebihi batas ukuran.";
      uploadFile_.close();
      LittleFS.remove(uploadTempPath_.c_str());
      return;
    }
    const size_t written = uploadFile_.write(upload.buf, upload.currentSize);
    uploadBytes_ += written;
    if (written != upload.currentSize) {
      uploadFailed_ = true;
      uploadError_ = "Penyimpanan penuh atau gagal menulis file.";
      uploadFile_.close();
      LittleFS.remove(uploadTempPath_.c_str());
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (uploadFile_) uploadFile_.close();
    if (uploadFailed_) {
      if (filesystemReady_) LittleFS.remove(uploadTempPath_.c_str());
      return;
    }
    File file = LittleFS.open(uploadTempPath_.c_str(), "r");
    const bool valid =
        file && (kind == MediaUploadKind::Gif ? validGif(file) : validWav(file));
    file.close();
    if (!valid) {
      uploadFailed_ = true;
      uploadError_ =
          kind == MediaUploadKind::Gif
              ? "GIF tidak valid atau ukurannya di luar batas (maks. 320x84)."
              : "WAV harus PCM mono 8-bit, 8 kHz, maks. 10 detik.";
      LittleFS.remove(uploadTempPath_.c_str());
    } else if (!replaceFile(uploadTempPath_, uploadTargetPath_)) {
      uploadFailed_ = true;
      uploadError_ = "Gagal mengganti media tersimpan.";
      LittleFS.remove(uploadTempPath_.c_str());
    } else {
      preferences_.putString(nameKey(kind, uploadSlot_).c_str(), uploadName_);
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (uploadFile_) uploadFile_.close();
    if (filesystemReady_) LittleFS.remove(uploadTempPath_.c_str());
    uploadFailed_ = true;
    uploadError_ = "Unggahan dibatalkan.";
  }
}

void MediaManager::handleUploadResult() {
  if (uploadFailed_) {
    server_.send(400, "text/plain; charset=utf-8", uploadError_);
  } else {
    server_.send(200, "text/plain; charset=utf-8",
                 "File tersimpan di slot " + String(uploadSlot_ + 1) +
                     ". Pilih dan aktifkan file tersebut di bawah.");
  }
}

String MediaManager::itemsJson(MediaUploadKind kind) const {
  String body = "[";
  bool first = true;
  for (int8_t slot = 0; slot < SLOT_COUNT; ++slot) {
    const String path = slotPath(kind, slot);
    if (!LittleFS.exists(path.c_str())) continue;
    File file = LittleFS.open(path.c_str(), "r");
    const size_t size = file ? file.size() : 0;
    file.close();
    String name = preferences_.getString(nameKey(kind, slot).c_str(), "");
    if (name.isEmpty()) {
      name = String(kind == MediaUploadKind::Gif ? "Animasi " : "Suara ") +
             String(static_cast<int>(slot) + 1);
    }
    if (!first) body += ',';
    first = false;
    body += "{\"slot\":" + String(static_cast<int>(slot)) +
            ",\"name\":\"" + escapeJson(name) + "\",\"size\":" +
            String(size) + "}";
  }
  body += ']';
  return body;
}

void MediaManager::handleStatus() {
  lastActivityAt_ = millis();
  const size_t totalBytes =
      filesystemReady_ ? LittleFS.totalBytes() : 0;
  const size_t usedBytes = filesystemReady_ ? LittleFS.usedBytes() : 0;
  const size_t freeBytes = totalBytes > usedBytes ? totalBytes - usedBytes : 0;
  const String body =
      "{\"gifs\":" + (filesystemReady_ ? itemsJson(MediaUploadKind::Gif) : "[]") +
      ",\"wavs\":" + (filesystemReady_ ? itemsJson(MediaUploadKind::Wav) : "[]") +
      ",\"activeGif\":" + String(static_cast<int>(activeGifSlot_)) +
      ",\"activeWav\":" + String(static_cast<int>(activeWavSlot_)) +
      ",\"usedBytes\":" + String(usedBytes) +
      ",\"totalBytes\":" + String(totalBytes) +
      ",\"freeBytes\":" + String(freeBytes) + "}";
  server_.send(200, "application/json", body);
}

void MediaManager::handleSelect() {
  lastActivityAt_ = millis();
  const String type = server_.arg("type");
  const MediaUploadKind kind =
      type == "gif" ? MediaUploadKind::Gif
                    : type == "wav" ? MediaUploadKind::Wav
                                    : MediaUploadKind::None;
  int slot = 0;
  if (kind == MediaUploadKind::None || !parseSlot(server_, true, slot)) {
    server_.send(400, "text/plain; charset=utf-8", "Pilihan media tidak valid.");
    return;
  }
  if (slot >= 0 &&
      (!filesystemReady_ ||
       !LittleFS.exists(slotPath(kind, static_cast<int8_t>(slot)).c_str()))) {
    server_.send(404, "text/plain; charset=utf-8", "File media tidak ditemukan.");
    return;
  }

  if (kind == MediaUploadKind::Gif) {
    activeGifSlot_ = static_cast<int8_t>(slot);
    preferences_.putChar("gifSlot", activeGifSlot_);
  } else {
    activeWavSlot_ = static_cast<int8_t>(slot);
    preferences_.putChar("wavSlot", activeWavSlot_);
  }
  server_.send(200, "text/plain; charset=utf-8",
               slot < 0 ? "Media bawaan dipilih."
                        : "Media pilihan berhasil diaktifkan.");
}

void MediaManager::handleDelete() {
  lastActivityAt_ = millis();
  if (!filesystemReady_) {
    server_.send(503, "text/plain; charset=utf-8",
                 "Penyimpanan media belum siap.");
    return;
  }
  const String type = server_.arg("type");
  const MediaUploadKind kind =
      type == "gif" ? MediaUploadKind::Gif
                    : type == "wav" ? MediaUploadKind::Wav
                                    : MediaUploadKind::None;
  int slot = 0;
  if (kind == MediaUploadKind::None || !parseSlot(server_, false, slot)) {
    server_.send(400, "text/plain; charset=utf-8", "Jenis media tidak valid.");
    return;
  }
  const String path = slotPath(kind, static_cast<int8_t>(slot));
  if (!LittleFS.exists(path.c_str()) || !LittleFS.remove(path.c_str())) {
    server_.send(404, "text/plain; charset=utf-8", "File media tidak ditemukan.");
    return;
  }
  preferences_.remove(nameKey(kind, static_cast<int8_t>(slot)).c_str());
  if (kind == MediaUploadKind::Gif && activeGifSlot_ == slot) {
    activeGifSlot_ = -1;
    preferences_.putChar("gifSlot", -1);
  } else if (kind == MediaUploadKind::Wav && activeWavSlot_ == slot) {
    activeWavSlot_ = -1;
    preferences_.putChar("wavSlot", -1);
  }
  server_.send(200, "text/plain; charset=utf-8",
               "Media dihapus. Pilihan aktif kembali ke bawaan.");
}

void MediaManager::handleServe(MediaUploadKind kind, const char* contentType) {
  lastActivityAt_ = millis();
  int slot = 0;
  if (!filesystemReady_ || !parseSlot(server_, false, slot)) {
    server_.send(404, "text/plain; charset=utf-8", "File media tidak ditemukan.");
    return;
  }
  const String path = slotPath(kind, static_cast<int8_t>(slot));
  File file = LittleFS.open(path.c_str(), "r");
  if (!file) {
    server_.send(404, "text/plain; charset=utf-8", "File media tidak ditemukan.");
    return;
  }
  server_.streamFile(file, contentType);
  file.close();
}

void MediaManager::registerRoutes() {
  server_.on("/media/status", HTTP_GET, [this]() { handleStatus(); });
  server_.on("/media/gif", HTTP_GET,
             [this]() { handleServe(MediaUploadKind::Gif, "image/gif"); });
  server_.on("/media/wav", HTTP_GET,
             [this]() { handleServe(MediaUploadKind::Wav, "audio/wav"); });
  server_.on("/media/select", HTTP_POST, [this]() { handleSelect(); });
  server_.on("/media/delete", HTTP_POST, [this]() { handleDelete(); });
  server_.on("/media/gif", HTTP_POST, [this]() { handleUploadResult(); },
             [this]() { handleUpload(MediaUploadKind::Gif); });
  server_.on("/media/wav", HTTP_POST, [this]() { handleUploadResult(); },
             [this]() { handleUpload(MediaUploadKind::Wav); });
}
