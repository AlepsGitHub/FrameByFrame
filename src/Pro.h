// FrameByFrame - Pro features and licence keys
//
// The free version (built from the public repository) does not contain the Pro features.
// The official app contains them and unlocks them with a licence key (email + key), checked
// offline with an Ed25519 signature: the app only holds the public key, so keys can't be forged.
#pragma once
#include <string>

namespace pro {

enum class Feature { AutoCaptions, Export4K, ExportHEVC, HardwareEncode, ReduceNoise, EnhanceVoice, TextToSpeech, AutoDuck };

bool built();      // this build contains the Pro features (official app)
bool unlocked();   // built() and a valid licence is active
void load();       // reads the saved licence (call once at start-up)
bool activate(const std::string& email, const std::string& key, std::string& err);
void deactivate();
std::string licensedTo();

// Checks a key against an email. Returns false for any key in builds without Pro.
bool verify(const std::string& email, const std::string& key);

const char* name(Feature f);
// Hover text for a locked feature: what it does and that it's a Pro feature.
std::string lockedTip(Feature f);
// Export: the highest resolution (short side) the current licence allows.
int maxShortSide();

#ifdef FBF_TESTS
void unlockForTests();
#endif

}  // namespace pro
