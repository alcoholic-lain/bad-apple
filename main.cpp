// main.cpp
#include <opencv2/opencv.hpp>
#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>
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
#include <sys/ioctl.h>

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
    
    // Paths
    const std::string BASE_DIR = "larping";
    
    // Conversion settings
    const int ASCII_WIDTH = 100;
    const int FRAME_WIDTH = 160;
    const int FRAME_HEIGHT = 120;
}

// ==================== TERMINAL UTILITIES ====================
class Terminal {
private:
    static struct termios orig_termios;
    
public:
    static void disableRawMode() {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
    }
    
    static void enableRawMode() {
        tcgetattr(STDIN_FILENO, &orig_termios);
        atexit(disableRawMode);
        
        struct termios raw = orig_termios;
        raw.c_lflag &= ~(ECHO | ICANON);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 1;
        
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    }
    
    static int kbhit() {
        int byteswaiting;
        ioctl(STDIN_FILENO, FIONREAD, &byteswaiting);
        return byteswaiting;
    }
    
    static void clear() { system("clear"); }
    static void hideCursor() { std::cout << "\033[?25l" << std::flush; }
    static void showCursor() { std::cout << "\033[?25h" << std::flush; }
};

struct termios Terminal::orig_termios;

// ==================== VIDEO DOWNLOADER ====================
class VideoDownloader {
private:
    std::string url;
    std::string projectDir;
    
    bool executeCommand(const std::string& cmd) {
        return system(cmd.c_str()) == 0;
    }
    
public:
    VideoDownloader(const std::string& url, const std::string& dir) 
        : url(url), projectDir(dir) {}
    
    bool downloadVideo() {
        std::cout << "Downloading video..." << std::endl;
        std::string videoPath = projectDir + "/video.webm";
        std::string cmd = "yt-dlp --no-playlist -o '" + videoPath + "' '" + url + "' 2>&1";
        
        if (executeCommand(cmd) && fs::exists(videoPath)) {
            std::cout << "✓ Video downloaded" << std::endl;
            return true;
        }
        
        std::cerr << "✗ Video download failed" << std::endl;
        return false;
    }
    
    bool downloadAudio() {
        std::cout << "Downloading audio..." << std::endl;
        std::string audioPath = projectDir + "/audio.mp3";
        std::string cmd = "yt-dlp -x --audio-format mp3 --no-playlist -o '" + audioPath + "' '" + url + "' 2>&1";
        
        if (executeCommand(cmd) && fs::exists(audioPath)) {
            std::cout << "✓ Audio downloaded" << std::endl;
            return true;
        }
        
        std::cout << "⚠ Audio download failed, continuing without audio" << std::endl;
        return false;
    }
};

// ==================== FRAME EXTRACTOR ====================
class FrameExtractor {
private:
    std::string videoPath;
    std::string framesDir;
    
public:
    FrameExtractor(const std::string& video, const std::string& frames) 
        : videoPath(video), framesDir(frames) {}
    
    bool extract() {
        if (!fs::exists(videoPath)) {
            std::cerr << "✗ Video file not found: " << videoPath << std::endl;
            return false;
        }
        
        std::cout << "Extracting frames..." << std::endl;
        fs::create_directories(framesDir);
        
        std::stringstream cmd;
        cmd << "ffmpeg -i '" << videoPath << "' -vf 'fps=" << Config::FPS 
            << ",scale=" << Config::FRAME_WIDTH << ":" << Config::FRAME_HEIGHT 
            << "' " << framesDir << "/frame_%04d.png 2>&1 | grep -E 'frame=|error|Error'";
        
        if (system(cmd.str().c_str()) == 0 || fs::exists(framesDir + "/frame_0001.png")) {
            std::cout << "✓ Frames extracted" << std::endl;
            return true;
        }
        
        std::cerr << "✗ Frame extraction failed" << std::endl;
        return false;
    }
};

// ==================== ASCII CONVERTER ====================
class AsciiConverter {
private:
    std::string framesDir;
    std::string asciiDir;
    
    std::string imageToAscii(const std::string& imagePath, int width) {
        const char* ASCII_CHARS = " .:-=+*#%@";
        
        cv::Mat img = cv::imread(imagePath, cv::IMREAD_GRAYSCALE);
        if (img.empty()) return "";
        
        int height = (int)(width * ((double)img.rows / img.cols) * 0.55);
        cv::Mat resized;
        cv::resize(img, resized, cv::Size(width, height));
        
        std::string ascii;
        ascii.reserve(width * height + height);
        
        for (int y = 0; y < resized.rows; y++) {
            for (int x = 0; x < resized.cols; x++) {
                unsigned char pixel = resized.at<unsigned char>(y, x);
                ascii += ASCII_CHARS[pixel * strlen(ASCII_CHARS) / 256];
            }
            ascii += '\n';
        }
        
        return ascii;
    }
    
public:
    AsciiConverter(const std::string& frames, const std::string& ascii)
        : framesDir(frames), asciiDir(ascii) {}
    
    bool convert() {
        if (!fs::exists(framesDir)) {
            std::cerr << "✗ Frames directory not found" << std::endl;
            return false;
        }
        
        fs::create_directories(asciiDir);
        
        std::vector<std::string> frameFiles;
        for (const auto& entry : fs::directory_iterator(framesDir)) {
            if (entry.path().extension() == ".png") {
                frameFiles.push_back(entry.path().string());
            }
        }
        
        std::sort(frameFiles.begin(), frameFiles.end());
        
        if (frameFiles.empty()) {
            std::cerr << "✗ No frames found" << std::endl;
            return false;
        }
        
        // Check if already converted
        size_t existingCount = 0;
        if (fs::exists(asciiDir)) {
            for (const auto& entry : fs::directory_iterator(asciiDir)) {
                if (entry.path().extension() == ".txt") existingCount++;
            }
        }
        
        if (existingCount == frameFiles.size() && existingCount > 0) {
            std::cout << "✓ ASCII frames already exist (" << existingCount << " files)" << std::endl;
            return true;
        }
        
        std::cout << "Converting " << frameFiles.size() << " frames to ASCII..." << std::endl;
        
        for (size_t i = 0; i < frameFiles.size(); i++) {
            if (i % 100 == 0) {
                std::cout << "  " << (i+1) << "/" << frameFiles.size() << std::endl;
            }
            
            std::string ascii = imageToAscii(frameFiles[i], Config::ASCII_WIDTH);
            
            char outputFile[512];
            snprintf(outputFile, sizeof(outputFile), "%s/frame_%04zu.txt", 
                     asciiDir.c_str(), i);
            
            std::ofstream out(outputFile);
            out << ascii;
        }
        
        std::cout << "✓ Converted " << frameFiles.size() << " frames" << std::endl;
        return true;
    }
};

// ==================== AUDIO PLAYER ====================
class AudioPlayer {
private:
    Mix_Music* music;
    bool initialized;
    
public:
    AudioPlayer() : music(nullptr), initialized(false) {}
    
    bool init(const std::string& filename) {
        if (SDL_Init(SDL_INIT_AUDIO) < 0) return false;
        if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0) {
            SDL_Quit();
            return false;
        }
        
        music = Mix_LoadMUS(filename.c_str());
        if (!music) {
            Mix_CloseAudio();
            SDL_Quit();
            return false;
        }
        
        initialized = true;
        return true;
    }
    
    void play() { if (initialized && music) Mix_PlayMusic(music, 0); }
    void pause() { if (initialized) Mix_PauseMusic(); }
    void resume() { if (initialized) Mix_ResumeMusic(); }
    void stop() { if (initialized) Mix_HaltMusic(); }
    void setPosition(double seconds) { if (initialized && music) Mix_SetMusicPosition(seconds); }
    
    ~AudioPlayer() {
        if (music) Mix_FreeMusic(music);
        if (initialized) {
            Mix_CloseAudio();
            SDL_Quit();
        }
    }
};

// ==================== ASCII PLAYER ====================
class AsciiPlayer {
private:
    std::vector<std::string> frames;
    AudioPlayer* audio;
    bool hasAudio;
    
    std::string scaleFrame(const std::string& frame, double scale) {
        if (scale == 1.0) return frame;
        
        std::vector<std::string> lines;
        std::string line;
        std::istringstream iss(frame);
        while (std::getline(iss, line)) lines.push_back(line);
        
        if (lines.empty()) return frame;
        
        int origHeight = lines.size();
        int origWidth = lines[0].length();
        int newHeight = std::max(1, (int)(origHeight * scale));
        int newWidth = std::max(1, (int)(origWidth * scale));
        
        std::string result;
        for (int y = 0; y < newHeight; y++) {
            int srcY = std::min((int)(y / scale), origHeight - 1);
            for (int x = 0; x < newWidth; x++) {
                int srcX = std::min((int)(x / scale), (int)lines[srcY].length() - 1);
                result += lines[srcY][srcX];
            }
            result += '\n';
        }
        
        return result;
    }
    
public:
    AsciiPlayer() : audio(nullptr), hasAudio(false) {}
    
    bool loadFrames(const std::string& asciiDir) {
        if (!fs::exists(asciiDir)) {
            std::cerr << "✗ ASCII frames directory not found" << std::endl;
            return false;
        }
        
        std::vector<std::string> frameFiles;
        for (const auto& entry : fs::directory_iterator(asciiDir)) {
            if (entry.path().extension() == ".txt") {
                frameFiles.push_back(entry.path().string());
            }
        }
        
        std::sort(frameFiles.begin(), frameFiles.end());
        
        if (frameFiles.empty()) {
            std::cerr << "✗ No ASCII frames found" << std::endl;
            return false;
        }
        
        std::cout << "Loading " << frameFiles.size() << " frames..." << std::endl;
        frames.reserve(frameFiles.size());
        
        for (size_t i = 0; i < frameFiles.size(); i++) {
            if (i % 500 == 0) {
                std::cout << "  " << i << "/" << frameFiles.size() << std::endl;
            }
            
            std::ifstream file(frameFiles[i]);
            std::string content((std::istreambuf_iterator<char>(file)),
                               std::istreambuf_iterator<char>());
            frames.push_back(content);
        }
        
        std::cout << "✓ All frames loaded" << std::endl;
        return true;
    }
    
    bool loadAudio(const std::string& audioPath) {
        if (!fs::exists(audioPath)) {
            std::cout << "⚠ Audio file not found, continuing without audio" << std::endl;
            return false;
        }
        
        audio = new AudioPlayer();
        if (audio->init(audioPath)) {
            hasAudio = true;
            std::cout << "✓ Audio loaded" << std::endl;
            return true;
        }
        
        delete audio;
        audio = nullptr;
        std::cout << "⚠ Audio loading failed" << std::endl;
        return false;
    }
    
    void play() {
        if (frames.empty()) return;
        
        std::cout << "\n╔════════════════════════════════════════╗\n";
        std::cout << "║              CONTROLS                  ║\n";
        std::cout << "╠════════════════════════════════════════╣\n";
        std::cout << "║  Z/S     : Zoom in/out                 ║\n";
        std::cout << "║  Q/D     : Rewind/Forward 10s          ║\n";
        std::cout << "║  SPACE   : Pause/Resume                ║\n";
        std::cout << "║  A       : Quit                        ║\n";
        std::cout << "╚════════════════════════════════════════╝\n";
        std::cout << "\nStarting in 3 seconds..." << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(3));
        
        Terminal::enableRawMode();
        Terminal::hideCursor();
        
        if (hasAudio) audio->play();
        
        double scale = 1.0;
        bool paused = false;
        int currentFrame = 0;
        bool running = true;
        bool needsRedraw = true;
        
        const auto frameDuration = std::chrono::milliseconds(1000 / Config::FPS);
        const int SKIP_FRAMES = Config::FPS * Config::SKIP_SECONDS;
        
        while (running && currentFrame < (int)frames.size()) {
            auto frameStart = std::chrono::high_resolution_clock::now();
            bool inputHandled = false;
            
            // Handle input
            while (Terminal::kbhit()) {
                char c = tolower(getchar());
                
                if (c == Config::KEY_QUIT) {
                    running = false;
                    break;
                } else if (c == Config::KEY_ZOOM_IN) {
                    scale = std::min(scale + Config::ZOOM_STEP, Config::MAX_SCALE);
                    needsRedraw = inputHandled = true;
                } else if (c == Config::KEY_ZOOM_OUT) {
                    scale = std::max(scale - Config::ZOOM_STEP, Config::MIN_SCALE);
                    needsRedraw = inputHandled = true;
                } else if (c == Config::KEY_PAUSE) {
                    paused = !paused;
                    if (hasAudio) paused ? audio->pause() : audio->resume();
                    needsRedraw = inputHandled = true;
                } else if (c == Config::KEY_REWIND) {
                    currentFrame = std::max(0, currentFrame - SKIP_FRAMES);
                    if (hasAudio) audio->setPosition((double)currentFrame / Config::FPS);
                    needsRedraw = inputHandled = true;
                } else if (c == Config::KEY_FORWARD) {
                    currentFrame = std::min((int)frames.size() - 1, currentFrame + SKIP_FRAMES);
                    if (hasAudio) audio->setPosition((double)currentFrame / Config::FPS);
                    needsRedraw = inputHandled = true;
                }
            }
            
            if (!running) break;
            
            if (needsRedraw || !paused) {
                int currentSec = currentFrame / Config::FPS;
                int totalSec = frames.size() / Config::FPS;
                
                Terminal::clear();
                std::cout << scaleFrame(frames[currentFrame], scale);
                
                printf("\n%02d:%02d / %02d:%02d | Frame: %d/%zu | Scale: %d%% | %s%s",
                       currentSec / 60, currentSec % 60,
                       totalSec / 60, totalSec % 60,
                       currentFrame, frames.size(),
                       (int)(scale * 100),
                       paused ? "PAUSED" : "PLAYING",
                       hasAudio ? " | ♪" : "");
                std::cout << std::flush;
                
                needsRedraw = false;
            }
            
            if (!paused && !inputHandled) currentFrame++;
            
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::high_resolution_clock::now() - frameStart);
            auto sleepTime = frameDuration - elapsed;
            
            if (sleepTime.count() > 0) {
                std::this_thread::sleep_for(sleepTime);
            }
        }
        
        if (hasAudio) audio->stop();
        Terminal::showCursor();
        Terminal::disableRawMode();
        std::cout << "\n\n✓ Playback finished\n" << std::endl;
    }
    
    ~AsciiPlayer() { if (audio) delete audio; }
};

// ==================== VIDEO PROJECT ====================
class VideoProject {
private:
    std::string name;
    std::string projectDir;
    
    std::string getPath(const std::string& file) const {
        return projectDir + "/" + file;
    }
    
public:
    VideoProject(const std::string& projectName) : name(projectName) {
        projectDir = Config::BASE_DIR + "/" + name;
    }
    
    bool downloadAndPrepare(const std::string& url) {
        fs::create_directories(projectDir);
        
        VideoDownloader downloader(url, projectDir);
        if (!downloader.downloadVideo()) return false;
        downloader.downloadAudio();
        
        return prepare();
    }
    
    bool prepare() {
        // Clean old data
        fs::remove_all(getPath("frames"));
        fs::remove_all(getPath("ascii_frames"));
        
        FrameExtractor extractor(getPath("video.webm"), getPath("frames"));
        if (!extractor.extract()) return false;
        
        AsciiConverter converter(getPath("frames"), getPath("ascii_frames"));
        return converter.convert();
    }
    
    bool exists() const {
        return fs::exists(getPath("ascii_frames")) && 
               !fs::is_empty(getPath("ascii_frames"));
    }
    
    void play() {
        AsciiPlayer player;
        if (!player.loadFrames(getPath("ascii_frames"))) return;
        player.loadAudio(getPath("audio.mp3"));
        player.play();
    }
    
    std::string getName() const { return name; }
    std::string getDir() const { return projectDir; }
};

// ==================== PROJECT MANAGER ====================
class ProjectManager {
public:
    static std::vector<std::string> listProjects() {
        std::vector<std::string> projects;
        
        if (!fs::exists(Config::BASE_DIR)) return projects;
        
        for (const auto& entry : fs::directory_iterator(Config::BASE_DIR)) {
            if (entry.is_directory()) {
                projects.push_back(entry.path().filename().string());
            }
        }
        
        std::sort(projects.begin(), projects.end());
        return projects;
    }
    
    static void migrateOldFiles() {
        bool hasOld = fs::exists("frames") || 
                      fs::exists("ascii_frames") || 
                      fs::exists("bad_apple_audio.mp3") ||
                      fs::exists("【東方】Bad Apple!! ＰＶ【影絵】 [FtutLA63Cp8].webm");
        
        if (!hasOld) return;
        
        std::cout << "\n⚠ Found old Bad Apple files\n";
        std::cout << "Migrate to larping/bad_apple? (y/n): ";
        
        char choice;
        std::cin >> choice;
        std::cin.ignore();
        
        if (choice != 'y' && choice != 'Y') return;
        
        std::string target = Config::BASE_DIR + "/bad_apple";
        fs::create_directories(target);
        
        auto move = [&](const std::string& from, const std::string& to) {
            if (fs::exists(from)) {
                std::cout << "  Moving " << from << "..." << std::endl;
                fs::rename(from, to);
            }
        };
        
        move("frames", target + "/frames");
        move("ascii_frames", target + "/ascii_frames");
        move("bad_apple_audio.mp3", target + "/audio.mp3");
        move("【東方】Bad Apple!! ＰＶ【影絵】 [FtutLA63Cp8].webm", target + "/video.webm");
        
        std::cout << "✓ Migration complete\n" << std::endl;
    }
};

// ==================== MAIN MENU ====================
class MainMenu {
private:
    void displayHeader() {
        std::cout << "\n╔════════════════════════════════════════╗\n";
        std::cout << "║     ASCII VIDEO PLAYER - Bad Apple     ║\n";
        std::cout << "╚════════════════════════════════════════╝\n\n";
    }
    
    void displayProjects() {
        auto projects = ProjectManager::listProjects();
        
        if (projects.empty()) {
            std::cout << "No projects found.\n\n";
        } else {
            std::cout << "Available projects:\n";
            for (size_t i = 0; i < projects.size(); i++) {
                std::cout << "  " << (i + 1) << ". " << projects[i] << "\n";
            }
            std::cout << "\n";
        }
    }
    
    void playProject() {
        auto projects = ProjectManager::listProjects();
        
        if (projects.empty()) {
            std::cout << "\n✗ No projects available\n";
            return;
        }
        
        std::cout << "\nSelect project:\n";
        for (size_t i = 0; i < projects.size(); i++) {
            std::cout << "  " << (i + 1) << ". " << projects[i] << "\n";
        }
        std::cout << "\nEnter number (or 0 to cancel): ";
        
        int choice;
        std::cin >> choice;
        std::cin.ignore();
        
        if (choice < 1 || choice > (int)projects.size()) {
            std::cout << "Cancelled.\n";
            return;
        }
        
        VideoProject project(projects[choice - 1]);
        
        if (!project.exists()) {
            std::cout << "\n✗ Project not properly initialized\n";
            return;
        }
        
        project.play();
    }
    
    void downloadNew() {
        std::string url, name;
        
        std::cout << "\nEnter YouTube URL: ";
        std::getline(std::cin, url);
        
        std::cout << "Enter project name: ";
        std::getline(std::cin, name);
        
        if (name.empty() || url.empty()) {
            std::cout << "✗ Name and URL cannot be empty\n";
            return;
        }
        
        // Sanitize name
        std::replace(name.begin(), name.end(), ' ', '_');
        std::replace(name.begin(), name.end(), '/', '_');
        
        VideoProject project(name);
        
        if (project.downloadAndPrepare(url)) {
            std::cout << "\n✓ Video prepared successfully!\n";
            std::cout << "Play now? (y/n): ";
            
            char play;
            std::cin >> play;
            std::cin.ignore();
            
            if (play == 'y' || play == 'Y') {
                project.play();
            }
        } else {
            std::cout << "\n✗ Failed to prepare video\n";
        }
    }
    
    void reconvert() {
        auto projects = ProjectManager::listProjects();
        
        if (projects.empty()) {
            std::cout << "\n✗ No projects available\n";
            return;
        }
        
        std::cout << "\nSelect project to reconvert:\n";
        for (size_t i = 0; i < projects.size(); i++) {
            std::cout << "  " << (i + 1) << ". " << projects[i] << "\n";
        }
        std::cout << "\nEnter number (or 0 to cancel): ";
        
        int choice;
        std::cin >> choice;
        std::cin.ignore();
        
        if (choice < 1 || choice > (int)projects.size()) {
            std::cout << "Cancelled.\n";
            return;
        }
        
        VideoProject project(projects[choice - 1]);
        
        if (project.prepare()) {
            std::cout << "\n✓ Re-conversion complete\n";
            std::cout << "Play now? (y/n): ";
            
            char play;
            std::cin >> play;
            std::cin.ignore();
            
            if (play == 'y' || play == 'Y') {
                project.play();
            }
        } else {
            std::cout << "\n✗ Re-conversion failed\n";
        }
    }
    
public:
    void run() {
        ProjectManager::migrateOldFiles();
        
        while (true) {
            displayHeader();
            displayProjects();
            
            std::cout << "1. Play project\n";
            std::cout << "2. Download new video from YouTube\n";
            std::cout << "3. Re-convert existing project\n";
            std::cout << "4. Exit\n";
            std::cout << "\nChoice: ";
            
            int choice;
            std::cin >> choice;
            std::cin.ignore();
            
            switch (choice) {
                case 1: playProject(); break;
                case 2: downloadNew(); break;
                case 3: reconvert(); break;
                case 4: std::cout << "\nGoodbye!\n"; return;
                default: std::cout << "\n✗ Invalid choice\n";
            }
        }
    }
};

// ==================== MAIN ====================
int main() {
    MainMenu menu;
    menu.run();
    return 0;
}
