#include "../Source/Digger.h"
#include <iostream>
int main (int n, char** a) { for (int i = 1; i < n; ++i) { faceb::Stereo s; juce::String e; const bool ok = decodeAudio (juce::File (a[i]), s, 400, e); juce::File o (juce::String (a[i]) + ".f32"); o.deleteFile(); juce::FileOutputStream f (o); for (size_t k = 0; k < s[0].size(); ++k) { f.writeFloat (s[0][k]); f.writeFloat (s[1][k]); } std::cout << a[i] << " " << ok << " " << s[0].size() << std::endl; } }
