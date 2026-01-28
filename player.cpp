// player.cpp
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <sstream>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>

namespace fs = std::filesystem;

// ==================== CONFIGURATION ====================
namespace Config {
    // Control keys
    const char KEY_QUIT = 'a';
    const char KEY_ZOOM_IN = 'z';
    const char KEY_ZOOM_OUT = 's';
    const char KEY_PAUSE = ' ';
    const char KEY_REWIND = 'q';
    const char KEY_FORWARD = 'd';
    
    // Playback settings
    const int FPS = 30;
    const int SKIP_SECONDS = 10;
    
    // Zoom settings
    const double ZOOM_STEP = 0.1;
    const double MIN_SCALE = 0.3;
    const double MAX_SCALE = 3.0;
    
    // Audio file
    const char* AUDIO_FILE = "bad_apple_audio.mp3";
}
// ======================================================

// Terminal input helpers
struct termios orig_termios;

void disableRawMode() {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}

void enableRawMode() {
    tcgetattr(STDIN_FILENO, &orig_termios);
    atexit(disableRawMode);
    
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(ECHO | ICANON);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1;
    
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

int kbhit() {
    int byteswaiting;
    ioctl(STDIN_FILENO, FIONREAD, &byteswaiting);
    return byteswaiting;
}

void clearScreen() {
    system("clear");
}

void hideCursor() {
    std::cout << "\033[?25l" << std::flush;
}

void showCursor() {
    std::cout << "\033[?25h" << std::flush;
}

std::string scaleFrame(const std::string& frame, double scale) {
    if (scale == 1.0) return frame;
    
    std::vector<std::string> lines;
    std::string line;
    std::istringstream iss(frame);
    
    while (std::getline(iss, line)) {
        lines.push_back(line);
    }
    
    if (lines.empty()) return frame;
    
    int origHeight = lines.size();
    int origWidth = lines[0].length();
    
    int newHeight = (int)(origHeight * scale);
    int newWidth = (int)(origWidth * scale);
    
    if (newHeight < 1) newHeight = 1;
    if (newWidth < 1) newWidth = 1;
    
    std::string result;
    for (int y = 0; y < newHeight; y++) {
        int srcY = (int)(y / scale);
        if (srcY >= origHeight) srcY = origHeight - 1;
        
        for (int x = 0; x < newWidth; x++) {
            int srcX = (int)(x / scale);
            if (srcX >= (int)lines[srcY].length()) srcX = lines[srcY].length() - 1;
            
            result += lines[srcY][srcX];
        }
        result += '\n';
    }
    
    return result;
}

class AudioPlayer {
private:
    Mix_Music* music;
    bool initialized;
    
public:
    AudioPlayer() : music(nullptr), initialized(false) {}
    
    bool init(const char* filename) {
        // Initialize SDL audio
        if (SDL_Init(SDL_INIT_AUDIO) < 0) {
            std::cerr << "SDL initialization failed: " << SDL_GetError() << std::endl;
            return false;
        }
        
        // Initialize SDL_mixer
        if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
            std::cerr << "SDL_mixer initialization failed: " << Mix_GetError() << std::endl;
            SDL_Quit();
            return false;
        }
        
        // Load music
        music = Mix_LoadMUS(filename);
        if (!music) {
            std::cerr << "Failed to load music: " << Mix_GetError() << std::endl;
            Mix_CloseAudio();
            SDL_Quit();
            return false;
        }
        
        initialized = true;
        return true;
    }
    
    void play() {
        if (initialized && music) {
            Mix_PlayMusic(music, 0); // 0 = play once
        }
    }
    
    void pause() {
        if (initialized) {
            Mix_PauseMusic();
        }
    }
    
    void resume() {
        if (initialized) {
            Mix_ResumeMusic();
        }
    }
    
    void stop() {
        if (initialized) {
            Mix_HaltMusic();
        }
    }
    
    void setPosition(double seconds) {
        if (initialized && music) {
            Mix_SetMusicPosition(seconds);
        }
    }
    
    bool isPaused() {
        return initialized && Mix_PausedMusic();
    }
    
    bool isPlaying() {
        return initialized && Mix_PlayingMusic() && !Mix_PausedMusic();
    }
    
    ~AudioPlayer() {
        if (music) {
            Mix_FreeMusic(music);
        }
        if (initialized) {
            Mix_CloseAudio();
            SDL_Quit();
        }
    }
};

int main() {
    std::string asciiDir = "ascii_frames";
    
    // Check if ascii_frames directory exists
    if (!fs::exists(asciiDir)) {
        std::cerr << "Error: ascii_frames directory not found!" << std::endl;
        std::cerr << "Please run the converter first: ./build/converter" << std::endl;
        return 1;
    }
    
    // Get all ASCII frame files
    std::vector<std::string> frameFiles;
    for (const auto& entry : fs::directory_iterator(asciiDir)) {
        if (entry.path().extension() == ".txt") {
            frameFiles.push_back(entry.path().string());
        }
    }
    
    std::sort(frameFiles.begin(), frameFiles.end());
    
    if (frameFiles.empty()) {
        std::cerr << "Error: No ASCII frames found in " << asciiDir << std::endl;
        return 1;
    }
    
    std::cout << "Loaded " << frameFiles.size() << " frames" << std::endl;
    
    // Initialize audio
    AudioPlayer audio;
    bool hasAudio = false;
    if (fs::exists(Config::AUDIO_FILE)) {
        std::cout << "Loading audio..." << std::endl;
        if (audio.init(Config::AUDIO_FILE)) {
            hasAudio = true;
            std::cout << "Audio loaded successfully!" << std::endl;
        } else {
            std::cout << "Audio loading failed, continuing without audio." << std::endl;
        }
    } else {
        std::cout << "Audio file not found (" << Config::AUDIO_FILE << "), continuing without audio." << std::endl;
    }
    
    // PRE-LOAD all frames into memory for smooth playback
    std::cout << "Loading frames into memory..." << std::endl;
    std::vector<std::string> frames;
    frames.reserve(frameFiles.size());
    
    for (size_t i = 0; i < frameFiles.size(); i++) {
        if (i % 500 == 0) {
            std::cout << "Loading " << i << "/" << frameFiles.size() << "..." << std::endl;
        }
        
        std::ifstream file(frameFiles[i]);
        std::string frameContent;
        std::string line;
        while (std::getline(file, line)) {
            frameContent += line + "\n";
        }
        frames.push_back(frameContent);
    }
    
    std::cout << "\nControls:" << std::endl;
    std::cout << "  " << Config::KEY_ZOOM_IN << "        : Zoom in" << std::endl;
    std::cout << "  " << Config::KEY_ZOOM_OUT << "        : Zoom out" << std::endl;
    std::cout << "  SPACE      : Pause/Resume" << std::endl;
    std::cout << "  " << Config::KEY_REWIND << "        : Rewind " << Config::SKIP_SECONDS << " seconds" << std::endl;
    std::cout << "  " << Config::KEY_FORWARD << "        : Forward " << Config::SKIP_SECONDS << " seconds" << std::endl;
    std::cout << "  " << Config::KEY_QUIT << "        : Quit" << std::endl;
    std::cout << "\nStarting in 3 seconds..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(3));
    
    enableRawMode();
    hideCursor();
    
    // Start audio
    if (hasAudio) {
        audio.play();
    }
    
    // Animation state
    double scale = 1.0;
    bool paused = false;
    int currentFrame = 0;
    bool running = true;
    bool needsRedraw = true;
    
    const auto frameDuration = std::chrono::milliseconds(1000 / Config::FPS);
    const int SKIP_FRAMES = Config::FPS * Config::SKIP_SECONDS;
    
    auto startTime = std::chrono::high_resolution_clock::now();
    
    while (running && currentFrame < (int)frames.size()) {
        auto frameStart = std::chrono::high_resolution_clock::now();
        
        bool inputHandled = false;
        
        // Handle input
        while (kbhit()) {
            char c = getchar();
            char lower_c = tolower(c);
            
            if (lower_c == Config::KEY_QUIT) {
                running = false;
                break;
            } else if (lower_c == Config::KEY_ZOOM_IN) {
                scale += Config::ZOOM_STEP;
                if (scale > Config::MAX_SCALE) scale = Config::MAX_SCALE;
                needsRedraw = true;
                inputHandled = true;
            } else if (lower_c == Config::KEY_ZOOM_OUT) {
                scale -= Config::ZOOM_STEP;
                if (scale < Config::MIN_SCALE) scale = Config::MIN_SCALE;
                needsRedraw = true;
                inputHandled = true;
            } else if (c == Config::KEY_PAUSE) {
                paused = !paused;
                if (hasAudio) {
                    if (paused) {
                        audio.pause();
                    } else {
                        audio.resume();
                    }
                }
                needsRedraw = true;
                inputHandled = true;
            } else if (lower_c == Config::KEY_REWIND) {
                currentFrame -= SKIP_FRAMES;
                if (currentFrame < 0) currentFrame = 0;
                if (hasAudio) {
                    double seekPos = (double)currentFrame / Config::FPS;
                    audio.setPosition(seekPos);
                }
                needsRedraw = true;
                inputHandled = true;
            } else if (lower_c == Config::KEY_FORWARD) {
                currentFrame += SKIP_FRAMES;
                if (currentFrame >= (int)frames.size()) currentFrame = frames.size() - 1;
                if (hasAudio) {
                    double seekPos = (double)currentFrame / Config::FPS;
                    audio.setPosition(seekPos);
                }
                needsRedraw = true;
                inputHandled = true;
            }
        }
        
        if (!running) break;
        
        // Only redraw if needed
        if (needsRedraw || !paused) {
            // Calculate time position
            int currentSeconds = currentFrame / Config::FPS;
            int totalSeconds = frames.size() / Config::FPS;
            int currentMin = currentSeconds / 60;
            int currentSec = currentSeconds % 60;
            int totalMin = totalSeconds / 60;
            int totalSec = totalSeconds % 60;
            
            // Display frame
            clearScreen();
            std::string displayFrame = scaleFrame(frames[currentFrame], scale);
            std::cout << displayFrame;
            
            // Status line
            char timeStr[64];
            snprintf(timeStr, sizeof(timeStr), "%02d:%02d / %02d:%02d", 
                     currentMin, currentSec, totalMin, totalSec);
            
            std::cout << "\nTime: " << timeStr 
                      << " | Frame: " << currentFrame << "/" << frames.size() 
                      << " | Scale: " << (int)(scale * 100) << "% | "
                      << (paused ? "PAUSED" : "PLAYING")
                      << (hasAudio ? " | ♪" : "") << std::flush;
            
            needsRedraw = false;
        }
        
        // Advance frame only if playing and no input was handled
        if (!paused && !inputHandled) {
            currentFrame++;
        }
        
        // Maintain framerate
        auto frameEnd = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(frameEnd - frameStart);
        auto sleepTime = frameDuration - elapsed;
        
        if (sleepTime.count() > 0) {
            std::this_thread::sleep_for(sleepTime);
        }
    }
    
    // Stop audio
    if (hasAudio) {
        audio.stop();
    }
    
    showCursor();
    disableRawMode();
    std::cout << "\n\nAnimation finished!" << std::endl;
    
    return 0;
}
