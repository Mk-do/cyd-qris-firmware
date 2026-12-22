#pragma once

#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>
#include <WebServer.h>

enum class MediaUploadKind : uint8_t { None, Gif, Wav };

class MediaManager {
 public:
  static constexpr int8_t SLOT_COUNT = 4;
  static constexpr uint32_t MAX_WAV_FILE_BYTES = 80UL * 1024UL;

  MediaManager(Preferences& preferences, WebServer& server,
               uint32_t& lastActivityAt);
  void begin(bool filesystemReady);
  void loadSettings();
  void registerRoutes();

  int8_t activeGifSlot() const { return activeGifSlot_; }
  int8_t activeWavSlot() const { return activeWavSlot_; }
  String gifPath(int8_t slot) const;
  String wavPath(int8_t slot) const;

 private:
  String slotPath(MediaUploadKind kind, int8_t slot) const;
  String nameKey(MediaUploadKind kind, int8_t slot) const;
  void handleUpload(MediaUploadKind kind);
  void handleUploadResult();
  void handleStatus();
  void handleSelect();
  void handleDelete();
  void handleServe(MediaUploadKind kind, const char* contentType);
  String itemsJson(MediaUploadKind kind) const;
  bool validGif(File& file) const;
  bool validWav(File& file) const;
  bool replaceFile(const String& temporaryPath, const String& targetPath);

  Preferences& preferences_;
  WebServer& server_;
  uint32_t& lastActivityAt_;
  bool filesystemReady_ = false;
  int8_t activeGifSlot_ = -1;
  int8_t activeWavSlot_ = -1;
  File uploadFile_;
  String uploadTempPath_;
  String uploadTargetPath_;
  String uploadName_;
  int8_t uploadSlot_ = -1;
  uint32_t uploadBytes_ = 0;
  uint32_t uploadLimit_ = 0;
  bool uploadFailed_ = false;
  String uploadError_;
};
