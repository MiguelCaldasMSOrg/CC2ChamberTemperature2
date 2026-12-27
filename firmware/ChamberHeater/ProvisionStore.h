#pragma once

#include "ProvisionFrame.h"

class ProvisionStore {
public:
  static const char *key(ProvisionFrame::Kind kind) {
    switch (kind) {
      case ProvisionFrame::Kind::SSID:
        return "ssid";
      case ProvisionFrame::Kind::PASSWORD:
        return "password";
      case ProvisionFrame::Kind::SERVER_CERT:
        return "servercert";
      case ProvisionFrame::Kind::SERVER_KEY:
        return "serverkey";
      case ProvisionFrame::Kind::TOKEN:
        return "token";
    }
    return nullptr;
  }

  template <typename Preferences> static bool save(Preferences &prefs, ProvisionFrame &frame) {
    const char *name = key(frame.kind());
    bool ok = false;
    if (frame.complete() && name && prefs.begin("chamber-net", false)) {
      ok = prefs.putBytes(name, frame.data(), frame.size()) == frame.size();
      prefs.end();
    }
    // Clear even on storage failure; the caller must resubmit the credential.
    frame.clear();
    return ok;
  }

  template <typename Preferences> static bool erase(Preferences &prefs) {
    if (!prefs.begin("chamber-net", false)) {
      return false;
    }
    const bool ok = prefs.clear();
    prefs.end();
    return ok;
  }
};
