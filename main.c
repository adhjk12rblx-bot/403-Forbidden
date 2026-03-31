#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#endif

#if defined(_WIN32)
    #include <windows.h>
    #undef CloseWindow
    #undef ShowCursor
    #undef Rectangle
    #undef DrawText
    #undef GetCurrentTime
#elif defined(__APPLE__)
    #include <libgen.h>
    #include <mach-o/dyld.h>
    #include <unistd.h>
#endif

#include "raylib.h"
#include "raymath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdint.h>
#include <ctype.h>
#include <stdbool.h>

#define SCREEN_WIDTH 1280
#define SCREEN_HEIGHT 720

#define TOTAL_TARGET 500
#define MAX_CHOICES 4
#define MAX_PARTICLES 32
#define MAP_WIDTH 30
#define MAP_HEIGHT 220
#define TILE_TYPES 3
#define TILE_SIZE 96
#define DRAW_TILE_SIZE 136
#define INTRO_LINE_COUNT 7
#define STORY_NODE_COUNT 10
#define MAX_DIALOG_LINES 12
#define MAX_DIALOG_LINE_LEN 256
#define MONSTER_BREATHING_ROOM_MIN 280.0f
#define MONSTER_BREATHING_ROOM_MAX 520.0f

typedef enum {
    GAME_STATE_COVER,
    GAME_STATE_SETTINGS,
    GAME_STATE_INTRO,
    GAME_STATE_PLAYING,
    GAME_STATE_STORY,
    GAME_STATE_GAMEOVER
} GameState;

typedef enum {
    TILE_EMPTY = 0,
    TILE_STAIR_LEFT = 1,
    TILE_STAIR_RIGHT = 2
} TileType;

typedef enum {
    ENDING_NONE = 0,
    ENDING_EARLY_FAILURE = 1,
    ENDING_FINAL_FAILURE = 2,
    ENDING_SURRENDER = 3,
    ENDING_ACCEPTANCE = 4,
    ENDING_ENDLESS_CYCLE = 5,
    ENDING_DEFIANCE = 6
} EndingType;

typedef enum {
    PORTRAIT_NONE = 0,
    PORTRAIT_SISYPHUS = 1,
    PORTRAIT_MONSTER = 2,
    PORTRAIT_MESSENGER = 3
} PortraitType;

typedef struct {
    Vector2 pos;
    float alpha;
    float size;
    float speed;
    bool active;
} FootstepParticle;

typedef struct {
    Texture2D spriteSheet;
    int frameCount;
    float frameDelay;
    int frameWidth;
    int frameHeight;
    int currentFrame;
    float frameTimer;
} Animation;

typedef struct {
    int id;
    int triggerWordCount;
    const char* text;
    const char* choices[MAX_CHOICES];
    int choiceCount;
    int nextNode[MAX_CHOICES];
    EndingType setEnding[MAX_CHOICES];
    bool triggered;
} StoryNode;

typedef struct {
    Texture2D coverImg;
    Texture2D bgImg;
    Texture2D stoneImg;
    Texture2D uiBarImg;
    Texture2D tileTextures[TILE_TYPES];

    Sound typingSound;
    Sound errorSound;
    Music bgmCover;
    Music bgmGame;
    Music bgmStory;

    Animation sisyphusIdle;
    Animation sisyphusPush;
    Animation sisyphusStruggle;
    Animation demonIdle;
    Animation demonChase;

    Vector2 sisyphusPos;
    Vector2 demonPos;
    Vector2 stonePos;

    Camera2D camera;

    char currentWord[256];
    char inputBuffer[256];
    int wordIndex;

    char** wordList;
    int wordListCount;
    int lastDifficulty;

    int totalTyped;
    int correctTyped;
    float gameTime;
    float volume;

    bool isPaused;
    bool isGameStarted;
    bool isDemonActivated;
    bool isDemonCatch;

    Rectangle progressBar;

    int tileMap[MAP_HEIGHT][MAP_WIDTH];
    float totalMapScrollY;
    float tileSpeedModifier[TILE_TYPES];
    float currentTileSpeed;

    FootstepParticle particles[MAX_PARTICLES];
    int particleIndex;

    StoryNode storyNodes[STORY_NODE_COUNT];
    int activeStoryNode;
    EndingType chosenEnding;

    const char* introLines[INTRO_LINE_COUNT];
    int introLineIndex;

    char dialogueLines[MAX_DIALOG_LINES][MAX_DIALOG_LINE_LEN];
    int dialogueLineCount;
    int dialogueCurrentLine;
    float dialogueTransition;
    float dialogueTypeTimer;
    int dialogueVisibleChars;
    PortraitType dialoguePortrait;
} GameData;

static const char* GetExecutableDir(void) {
    static char finalPath[1024] = {0};
    char exePath[1024] = {0};

#if defined(_WIN32)
    if (GetModuleFileNameA(NULL, exePath, sizeof(exePath)) > 0) {
        char* lastSlash = strrchr(exePath, '\\');
        if (lastSlash) *lastSlash = '\0';
        strcpy(finalPath, exePath);
    } else {
        GetCurrentDirectoryA(sizeof(finalPath), finalPath);
    }
#elif defined(__APPLE__)
    uint32_t bufSize = sizeof(exePath);
    if (_NSGetExecutablePath(exePath, &bufSize) == 0) {
        char* dir = dirname(exePath);
        strcpy(finalPath, dir);
    } else {
        strcpy(finalPath, ".");
    }
#else
    strcpy(finalPath, ".");
#endif
    return finalPath;
}

static void SafeUnloadTexture(Texture2D t) { if (t.id != 0) UnloadTexture(t); }
static void SafeUnloadSound(Sound s) { if (s.frameCount > 0) UnloadSound(s); }
static void SafeUnloadMusic(Music m) { if (m.ctxData || m.frameCount > 0) UnloadMusicStream(m); }

static void InitParticles(GameData* g) {
    for (int i = 0; i < MAX_PARTICLES; i++) g->particles[i].active = false;
    g->particleIndex = 0;
}

static void SpawnFootstep(GameData* g, Vector2 p) {
    int i = g->particleIndex % MAX_PARTICLES;
    g->particleIndex++;
    g->particles[i].pos = p;
    g->particles[i].alpha = 0.95f;
    g->particles[i].size = 7 + rand() % 6;
    g->particles[i].speed = 12.0f;
    g->particles[i].active = true;
}

static void UpdateParticles(GameData* g, float dt) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!g->particles[i].active) continue;
        g->particles[i].alpha -= dt * 1.5f;
        g->particles[i].size += dt * 8.0f;
        g->particles[i].pos.y += g->particles[i].speed * dt;
        if (g->particles[i].alpha <= 0.0f) g->particles[i].active = false;
    }
}

static void DrawParticles(GameData* g) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!g->particles[i].active) continue;
        DrawCircleV(g->particles[i].pos, g->particles[i].size, Fade(WHITE, g->particles[i].alpha));
    }
}

static void LoadAnimationSheet(Animation* anim, const char* path, int frameCount, int cols, int rows, float frameDelay, Color fallback) {
    anim->spriteSheet = LoadTexture(path);

    if (anim->spriteSheet.id == 0 || anim->spriteSheet.width == 0 || anim->spriteSheet.height == 0) {
        int width = cols * 64;
        int height = rows * 80;
        Image img = GenImageColor(width, height, fallback);
        anim->spriteSheet = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    anim->frameCount = frameCount;
    anim->frameDelay = frameDelay;
    anim->frameWidth = (cols > 0) ? anim->spriteSheet.width / cols : 64;
    anim->frameHeight = (rows > 0) ? anim->spriteSheet.height / rows : 80;
    if (anim->frameWidth <= 0) anim->frameWidth = 64;
    if (anim->frameHeight <= 0) anim->frameHeight = 80;
    anim->currentFrame = 0;
    anim->frameTimer = 0.0f;
}

static void LoadAnimationResources(GameData* game) {
    const char* base = GetExecutableDir();
    char path[1024];

    sprintf(path, "%s/assets/images/sisyphus_idle_sheet.png", base);
    LoadAnimationSheet(&game->sisyphusIdle, path, 4, 4, 1, 0.10f, BLUE);

    sprintf(path, "%s/assets/images/sisyphus_push_sheet.png", base);
    LoadAnimationSheet(&game->sisyphusPush, path, 8, 4, 2, 0.08f, SKYBLUE);

    sprintf(path, "%s/assets/images/sisyphus_struggle_sheet.png", base);
    LoadAnimationSheet(&game->sisyphusStruggle, path, 3, 3, 1, 0.12f, DARKBLUE);

    sprintf(path, "%s/assets/images/demon_idle_sheet.png", base);
    LoadAnimationSheet(&game->demonIdle, path, 4, 4, 1, 0.11f, RED);

    sprintf(path, "%s/assets/images/demon_chase_sheet.png", base);
    LoadAnimationSheet(&game->demonChase, path, 6, 6, 1, 0.07f, MAROON);
}

static Rectangle GetCurrentFrameRect(Animation* anim) {
    if (!anim || anim->spriteSheet.id == 0 || anim->frameWidth <= 0 || anim->frameHeight <= 0) {
        return (Rectangle){0, 0, 64, 64};
    }

    int cols = anim->spriteSheet.width / anim->frameWidth;
    if (cols <= 0) cols = 1;

    int row = anim->currentFrame / cols;
    int col = anim->currentFrame % cols;

    return (Rectangle){
        (float)(col * anim->frameWidth),
        (float)(row * anim->frameHeight),
        (float)anim->frameWidth,
        (float)anim->frameHeight
    };
}

static void UpdateAnimation(Animation* anim, float dt) {
    if (anim->frameCount <= 0) return;
    anim->frameTimer += dt;
    if (anim->frameTimer >= anim->frameDelay) {
        anim->frameTimer = 0.0f;
        anim->currentFrame = (anim->currentFrame + 1) % anim->frameCount;
    }
}

static void InittileEffects(GameData* game) {
    for (int i = 0; i < TILE_TYPES; i++) game->tileSpeedModifier[i] = 1.0f;
    game->tileSpeedModifier[TILE_STAIR_LEFT] = 1.0f;
    game->tileSpeedModifier[TILE_STAIR_RIGHT] = 1.0f;
    game->currentTileSpeed = 1.0f;
}

static bool IsStairTile(int tileType) {
    return tileType == TILE_STAIR_LEFT || tileType == TILE_STAIR_RIGHT;
}

static int FindNearestStairXForRow(GameData* game, int row, float worldX) {
    if (row < 0 || row >= MAP_HEIGHT) return -1;

    int bestX = -1;
    float bestDist = 1000000.0f;
    for (int x = 0; x < MAP_WIDTH; x++) {
        if (!IsStairTile(game->tileMap[row][x])) continue;
        float tileCenter = x * TILE_SIZE + TILE_SIZE * 0.5f;
        float dist = fabsf(tileCenter - worldX);
        if (dist < bestDist) {
            bestDist = dist;
            bestX = x;
        }
    }
    return bestX;
}

static int FindBottomStairX(GameData* game) {
    return FindNearestStairXForRow(game, MAP_HEIGHT - 1, (float)(MAP_WIDTH / 2) * TILE_SIZE);
}

static void GenerateTileMap(GameData* game) {
    for (int y = 0; y < MAP_HEIGHT; y++) {
        for (int x = 0; x < MAP_WIDTH; x++) game->tileMap[y][x] = TILE_EMPTY;
    }

    int x = MAP_WIDTH / 2;
    int dir = 1;
    const int segmentHeight = 8;

    for (int segStart = MAP_HEIGHT - 1; segStart >= 0; segStart -= segmentHeight) {
        for (int step = 0; step < segmentHeight; step++) {
            int y = segStart - step;
            if (y < 0) break;

            int tileType = (dir > 0) ? TILE_STAIR_RIGHT : TILE_STAIR_LEFT;
            if (x < 1) x = 1;
            if (x > MAP_WIDTH - 2) x = MAP_WIDTH - 2;
            game->tileMap[y][x] = tileType;

            if (step >= segmentHeight - 2) {
                int landingX = x - dir;
                if (landingX >= 0 && landingX < MAP_WIDTH) {
                    game->tileMap[y][landingX] = tileType;
                }
            }

            if (step < segmentHeight - 1) {
                x += dir;
                if (x < 2) x = 2;
                if (x > MAP_WIDTH - 3) x = MAP_WIDTH - 3;
            }
        }
        dir *= -1;
    }
}

static void RecycleMapIfNeeded(GameData* game) {
    (void)game;
}

static void LoadTileTextures(GameData* game) {
    const char* base = GetExecutableDir();
    char path[1024];

    sprintf(path, "%s/assets/images/tile_stair_left.png", base);
    game->tileTextures[TILE_STAIR_LEFT] = LoadTexture(path);
    if (game->tileTextures[TILE_STAIR_LEFT].id == 0) {
        Image img = GenImageColor(TILE_SIZE, TILE_SIZE, (Color){125, 106, 93, 255});
        game->tileTextures[TILE_STAIR_LEFT] = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    sprintf(path, "%s/assets/images/tile_stair_right.png", base);
    game->tileTextures[TILE_STAIR_RIGHT] = LoadTexture(path);
    if (game->tileTextures[TILE_STAIR_RIGHT].id == 0) {
        Image img = GenImageColor(TILE_SIZE, TILE_SIZE, (Color){145, 126, 103, 255});
        game->tileTextures[TILE_STAIR_RIGHT] = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    game->tileTextures[TILE_EMPTY].id = 0;
}

static void LoadWordListFromFile(GameData* game, const char* path) {
    if (game->wordList) {
        for (int i = 0; i < game->wordListCount; i++) free(game->wordList[i]);
        free(game->wordList);
        game->wordList = NULL;
        game->wordListCount = 0;
    }

    FILE* f = fopen(path, "r");
    if (!f) return;

    char buf[1024];
    int count = 0;
    while (fgets(buf, sizeof(buf), f)) if (strlen(buf) > 1) count++;
    rewind(f);

    game->wordList = (char**)malloc(sizeof(char*) * count);
    while (fgets(buf, sizeof(buf), f)) {
        buf[strcspn(buf, "\r\n")] = '\0';
        if (strlen(buf) == 0) continue;
        for (char* p = buf; *p; ++p) *p = (char)tolower((unsigned char)*p);
        game->wordList[game->wordListCount] = (char*)malloc(strlen(buf) + 1);
        strcpy(game->wordList[game->wordListCount], buf);
        game->wordListCount++;
    }
    fclose(f);

    for (int i = game->wordListCount - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        char* tmp = game->wordList[i];
        game->wordList[i] = game->wordList[j];
        game->wordList[j] = tmp;
    }
}

static void LoadWordList(GameData* game) {
    const char* exeDir = GetExecutableDir();
    char path[1024];
    sprintf(path, "%s/assets/words/easy.txt", exeDir);
    LoadWordListFromFile(game, path);

    if (game->wordListCount == 0) {
        const char* fallback[] = {
            "sisyphus","stone","fate","hope","despair",
            "mountain","curse","duty","defiance","summit"
        };
        game->wordListCount = 10;
        game->wordList = (char**)malloc(sizeof(char*) * game->wordListCount);
        for (int i = 0; i < game->wordListCount; i++) {
            game->wordList[i] = (char*)malloc(strlen(fallback[i]) + 1);
            strcpy(game->wordList[i], fallback[i]);
        }
    }
}

static void SpawnNewWord(GameData* game) {
    if (game->wordListCount <= 0) return;
    int idx = rand() % game->wordListCount;
    strncpy(game->currentWord, game->wordList[idx], sizeof(game->currentWord) - 1);
    game->currentWord[sizeof(game->currentWord) - 1] = '\0';
    memset(game->inputBuffer, 0, sizeof(game->inputBuffer));
    game->wordIndex = 0;
}

static void SwitchDifficultyIfNeeded(GameData* game) {
    int newDifficulty = game->lastDifficulty;
    if (game->correctTyped < 100) newDifficulty = 0;
    else if (game->correctTyped < 250) newDifficulty = 1;
    else newDifficulty = 2;

    if (newDifficulty == game->lastDifficulty) return;
    game->lastDifficulty = newDifficulty;

    const char* exeDir = GetExecutableDir();
    char path[1024];
    if (newDifficulty == 0) sprintf(path, "%s/assets/words/easy.txt", exeDir);
    else if (newDifficulty == 1) sprintf(path, "%s/assets/words/medium.txt", exeDir);
    else sprintf(path, "%s/assets/words/hard.txt", exeDir);

    LoadWordListFromFile(game, path);
    SpawnNewWord(game);
}

static void InitIntroDialogue(GameData* game) {
    game->introLines[0] = "Divine messenger: How dare you blaspheme the god!";
    game->introLines[1] = "Sisyphus: Gods? They were meant to bless mankind. Yet they only wallow in filth.";
    game->introLines[2] = "Sisyphus: I saw their crimes. I resisted. And now they rage because they were exposed.";
    game->introLines[3] = "Divine messenger: Silence! Your crimes are unforgivable. Dare you still deny it? Repent in despair!";
    game->introLines[4] = "Sisyphus: Cast aside your ridiculous tricks! My foolish divine masters... You will never comprehend true conviction.";
    game->introLines[5] = "Divine messenger: Insolent mortal... You will soon learn your place.";
    game->introLines[6] = "The game begins.";
    game->introLineIndex = 0;
}

static void InitStoryNodes(GameData* game) {
    for (int i = 0; i < STORY_NODE_COUNT; i++) {
        game->storyNodes[i].id = i;
        game->storyNodes[i].triggered = false;
        game->storyNodes[i].choiceCount = 0;
        game->storyNodes[i].triggerWordCount = -1;
        game->storyNodes[i].text = "";
        for (int j = 0; j < MAX_CHOICES; j++) {
            game->storyNodes[i].choices[j] = NULL;
            game->storyNodes[i].nextNode[j] = -1;
            game->storyNodes[i].setEnding[j] = ENDING_NONE;
        }
    }

    // 100 characters - first doubt
    game->storyNodes[0].triggerWordCount = 100;
    game->storyNodes[0].text =
        "Monster:\n"
        "So you begin again. Another day. Another climb. Do you ever grow tired of the same dance, Sisyphus?\n\n"
        "Sisyphus:\n"
        "I have no choice.\n\n"
        "Monster:\n"
        "No choice? Or no courage to stop?";
    game->storyNodes[0].choices[0] = "Because I must.";
    game->storyNodes[0].choices[1] = "Because I hope.";
    game->storyNodes[0].choices[2] = "What if you're right?";
    game->storyNodes[0].choiceCount = 3;
    game->storyNodes[0].nextNode[0] = 1;
    game->storyNodes[0].nextNode[1] = 2;
    game->storyNodes[0].nextNode[2] = 3;

    // 250 characters - second layer
    game->storyNodes[1].triggerWordCount = 250;
    game->storyNodes[1].text =
        "Monster: Duty is your cage, Sisyphus.\n"
        "Sisyphus: It is my purpose.";
    game->storyNodes[1].choices[0] = "Then I will prove you wrong.";
    game->storyNodes[1].choices[1] = "Maybe you're right.";
    game->storyNodes[1].choiceCount = 2;
    game->storyNodes[1].nextNode[0] = 4; // 1.1
    game->storyNodes[1].nextNode[1] = 5; // 1.2

    game->storyNodes[2].triggerWordCount = 250;
    game->storyNodes[2].text =
        "Monster: Your hope is fragile.\n"
        "Sisyphus: Hope is worth the pain.";
    game->storyNodes[2].choices[0] = "Hope is not dying. It's getting stronger. I will reach the summit.";
    game->storyNodes[2].choices[1] = "I'm scared. What if my hope is just a lie?";
    game->storyNodes[2].choiceCount = 2;
    game->storyNodes[2].nextNode[0] = 6; // 2.1
    game->storyNodes[2].nextNode[1] = 7; // 2.2

    game->storyNodes[3].triggerWordCount = 250;
    game->storyNodes[3].text =
        "Monster: Let go. It's easier.\n"
        "Sisyphus hesitates.";
    game->storyNodes[3].choices[0] = "I can't stop. I have to keep going. Even if it's meaningless.";
    game->storyNodes[3].choices[1] = "I give up. Let the stone fall. I'm done.";
    game->storyNodes[3].choiceCount = 2;
    game->storyNodes[3].nextNode[0] = 8;         // 3.1
    game->storyNodes[3].nextNode[1] = -1;        // 3.2 = immediate ending
    game->storyNodes[3].setEnding[1] = ENDING_EARLY_FAILURE;

    // 400 characters - final route choice
    game->storyNodes[4].triggerWordCount = 400;   // 1.1
    game->storyNodes[4].text =
        "Monster:\n"
        "You're slower now. Your arms shake.\n\n"
        "Sisyphus:\n"
        "I will prove you wrong.";
    game->storyNodes[4].choices[0] = "I will reach the summit. For duty. For myself.";      // 1.1.1
    game->storyNodes[4].choices[1] = "My duty is breaking me. But I cannot stop.";           // 1.1.2
    game->storyNodes[4].choiceCount = 2;
    game->storyNodes[4].setEnding[0] = ENDING_DEFIANCE;
    game->storyNodes[4].setEnding[1] = ENDING_ENDLESS_CYCLE;

    game->storyNodes[5].triggerWordCount = 400;   // 1.2
    game->storyNodes[5].text =
        "Monster:\n"
        "Duty is a lie. Why fight it?\n\n"
        "Sisyphus doubts himself.";
    game->storyNodes[5].choices[0] = "I will reach the summit. To prove I am not a fool.";   // 1.2.1
    game->storyNodes[5].choices[1] = "Duty is a cage. I'm done being a prisoner.";            // 1.2.2
    game->storyNodes[5].choiceCount = 2;
    game->storyNodes[5].setEnding[0] = ENDING_ENDLESS_CYCLE;
    game->storyNodes[5].setEnding[1] = ENDING_SURRENDER;

    game->storyNodes[6].triggerWordCount = 400;   // 2.1
    game->storyNodes[6].text =
        "The summit is visible. The monster is almost beside him.\n\n"
        "Monster:\n"
        "You are tired. You are weak.\n\n"
        "Sisyphus:\n"
        "Anyone would be.";
    game->storyNodes[6].choices[0] = "I will reach the summit - and the stone will stay.";   // 2.1.1
    game->storyNodes[6].choices[1] = "I believe the stone will stay - but I'm terrified it won't."; // 2.1.2
    game->storyNodes[6].choiceCount = 2;
    game->storyNodes[6].setEnding[0] = ENDING_DEFIANCE;
    game->storyNodes[6].setEnding[1] = ENDING_ACCEPTANCE;

    game->storyNodes[7].triggerWordCount = 400;   // 2.2
    game->storyNodes[7].text =
        "Sisyphus trembles, but still climbs.\n\n"
        "Monster:\n"
        "Hope is a lie.\n\n"
        "Sisyphus must answer.";
    game->storyNodes[7].choices[0] = "Hope may be a lie - but I will push anyway. For myself."; // 2.2.1
    game->storyNodes[7].choices[1] = "I can't let go of hope. Even if it's a lie, it's all I have."; // 2.2.2
    game->storyNodes[7].choiceCount = 2;
    game->storyNodes[7].setEnding[0] = ENDING_ACCEPTANCE;
    game->storyNodes[7].setEnding[1] = ENDING_FINAL_FAILURE;

    game->storyNodes[8].triggerWordCount = 400;   // 3.1
    game->storyNodes[8].text =
        "Sisyphus is broken, but still moving.\n\n"
        "Monster:\n"
        "Trying is useless.\n\n"
        "Sisyphus whispers.";
    game->storyNodes[8].choices[0] = "I will keep pushing. Even if I'm broken. Even if it's meaningless."; // 3.1.1
    game->storyNodes[8].choices[1] = "I'm so tired of trying. But I can't stop. I'm trapped.";              // 3.1.2
    game->storyNodes[8].choiceCount = 2;
    game->storyNodes[8].setEnding[0] = ENDING_SURRENDER;
    game->storyNodes[8].setEnding[1] = ENDING_FINAL_FAILURE;

    // 500 characters - summit / ending confirmation
    game->storyNodes[9].triggerWordCount = 500;
    game->storyNodes[9].text =
        "The summit. The stone rests for one moment.\n\n"
        "Monster:\n"
        "So... you made it.\n\n"
        "Sisyphus:\n"
        "For now.";
    game->storyNodes[9].choices[0] = "Face the ending.";
    game->storyNodes[9].choiceCount = 1;
    game->storyNodes[9].nextNode[0] = -1;
}   

static void PositionActorsAtBottomOfStair(GameData* game) {
    int startX = FindBottomStairX(game);
    if (startX < 0) startX = MAP_WIDTH / 2;

    float worldX = startX * TILE_SIZE + TILE_SIZE * 0.50f;
    float worldY = (MAP_HEIGHT - 1) * TILE_SIZE + 8.0f;

    game->sisyphusPos = (Vector2){worldX, worldY};
    game->stonePos = (Vector2){game->sisyphusPos.x + 88.0f, game->sisyphusPos.y + 12.0f};
    game->demonPos = (Vector2){game->sisyphusPos.x - 40.0f, game->sisyphusPos.y + 280.0f};
}

static void InitGameplayValues(GameData* game) {
    GenerateTileMap(game);
    PositionActorsAtBottomOfStair(game);

    game->camera.target = game->sisyphusPos;
    game->camera.offset = (Vector2){SCREEN_WIDTH / 2.0f, SCREEN_HEIGHT / 2.0f};
    game->camera.rotation = 0.0f;
    game->camera.zoom = 0.85f;

    game->totalTyped = 0;
    game->correctTyped = 0;
    game->gameTime = 0.0f;
    game->isPaused = false;
    game->isGameStarted = false;
    game->isDemonActivated = false;
    game->isDemonCatch = false;
    game->progressBar = (Rectangle){50, 30, 0, 24};
    game->currentTileSpeed = 1.0f;
    game->totalMapScrollY = 0.0f;
    game->activeStoryNode = -1;
    game->chosenEnding = ENDING_NONE;
    game->dialogueLineCount = 0;
    game->dialogueCurrentLine = 0;
    game->dialogueTransition = 0.0f;
    game->dialogueTypeTimer = 0.0f;
    game->dialogueVisibleChars = 0;
    game->dialoguePortrait = PORTRAIT_NONE;
    memset(game->inputBuffer, 0, sizeof(game->inputBuffer));
    memset(game->currentWord, 0, sizeof(game->currentWord));
    game->wordIndex = 0;
    InitParticles(game);
    InitIntroDialogue(game);
    InitStoryNodes(game);
}

static void InitGameData(GameData* game) {
    memset(game, 0, sizeof(*game));
    game->volume = 1.0f;
    game->lastDifficulty = -1;
    InittileEffects(game);
    InitGameplayValues(game);
}

static void LoadGameResources(GameData* game) {
    const char* base = GetExecutableDir();
    char path[1024];

    LoadTileTextures(game);
    LoadAnimationResources(game);

    sprintf(path, "%s/assets/images/cover.png", base);
    game->coverImg = LoadTexture(path);
    if (game->coverImg.id == 0) {
        Image img = GenImageColor(SCREEN_WIDTH, SCREEN_HEIGHT, PURPLE);
        game->coverImg = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    sprintf(path, "%s/assets/images/background.png", base);
    game->bgImg = LoadTexture(path);
    if (game->bgImg.id == 0) {
        Image img = GenImageColor(SCREEN_WIDTH, SCREEN_HEIGHT, DARKGRAY);
        game->bgImg = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    sprintf(path, "%s/assets/images/stone.png", base);
    game->stoneImg = LoadTexture(path);
    if (game->stoneImg.id == 0) {
        Image img = GenImageColor(64, 64, GRAY);
        game->stoneImg = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    sprintf(path, "%s/assets/images/ui_bar.png", base);
    game->uiBarImg = LoadTexture(path);
    if (game->uiBarImg.id == 0) {
        Image img = GenImageColor(SCREEN_WIDTH - 100, 24, WHITE);
        game->uiBarImg = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    sprintf(path, "%s/assets/audio/sound_typing.mp3", base);
    game->typingSound = LoadSound(path);
    sprintf(path, "%s/assets/audio/sound_error.mp3", base);
    game->errorSound = LoadSound(path);
    sprintf(path, "%s/assets/audio/bgm_cover.mp3", base);
    game->bgmCover = LoadMusicStream(path);
    sprintf(path, "%s/assets/audio/bgm_game.mp3", base);
    game->bgmGame = LoadMusicStream(path);
    sprintf(path, "%s/assets/audio/bgm_story.mp3", base);
    game->bgmStory = LoadMusicStream(path);

    SetSoundVolume(game->typingSound, game->volume);
    SetSoundVolume(game->errorSound, game->volume);
    SetMusicVolume(game->bgmCover, game->volume);
    SetMusicVolume(game->bgmGame, game->volume);
    SetMusicVolume(game->bgmStory, game->volume);

    if (game->bgmCover.stream.buffer) PlayMusicStream(game->bgmCover);
}

static void UnloadGameResources(GameData* game) {
    SafeUnloadTexture(game->coverImg);
    SafeUnloadTexture(game->bgImg);
    SafeUnloadTexture(game->stoneImg);
    SafeUnloadTexture(game->uiBarImg);
    SafeUnloadTexture(game->tileTextures[TILE_STAIR_LEFT]);
    SafeUnloadTexture(game->tileTextures[TILE_STAIR_RIGHT]);

    SafeUnloadTexture(game->sisyphusIdle.spriteSheet);
    SafeUnloadTexture(game->sisyphusPush.spriteSheet);
    SafeUnloadTexture(game->sisyphusStruggle.spriteSheet);
    SafeUnloadTexture(game->demonIdle.spriteSheet);
    SafeUnloadTexture(game->demonChase.spriteSheet);

    SafeUnloadSound(game->typingSound);
    SafeUnloadSound(game->errorSound);
    SafeUnloadMusic(game->bgmCover);
    SafeUnloadMusic(game->bgmGame);
    SafeUnloadMusic(game->bgmStory);

    if (game->wordList) {
        for (int i = 0; i < game->wordListCount; i++) free(game->wordList[i]);
        free(game->wordList);
        game->wordList = NULL;
    }
}

static bool CheckDemonCatch(GameData* game) {
    Rectangle s = { game->sisyphusPos.x - 26, game->sisyphusPos.y - 46, 52, 92 };
    Rectangle d = { game->demonPos.x - 28, game->demonPos.y - 46, 56, 92 };
    return CheckCollisionRecs(s, d);
}

static void PushMonsterBack(GameData* game, float amount) {
    Vector2 dir = Vector2Subtract(game->demonPos, game->sisyphusPos);
    float len = Vector2Length(dir);
    if (len < 0.001f) dir = (Vector2){0.0f, 1.0f};
    else dir = Vector2Normalize(dir);

    float desired = len + amount;
    if (desired < MONSTER_BREATHING_ROOM_MIN) desired = MONSTER_BREATHING_ROOM_MIN;
    if (desired > MONSTER_BREATHING_ROOM_MAX) desired = MONSTER_BREATHING_ROOM_MAX;

    game->demonPos = Vector2Add(game->sisyphusPos, Vector2Scale(dir, desired));
}

static void ApplytileEffect(GameData* game, float dt) {
    int tileX = (int)(game->sisyphusPos.x / TILE_SIZE);
    int tileY = (int)(game->sisyphusPos.y / TILE_SIZE);
    if (tileX < 0 || tileX >= MAP_WIDTH || tileY < 0 || tileY >= MAP_HEIGHT) return;

    if (IsStairTile(game->tileMap[tileY][tileX])) {
        game->currentTileSpeed = 1.0f;

        static float footstepTimer = 0.0f;
        footstepTimer += dt;
        if (footstepTimer >= 0.22f && game->isGameStarted && !game->isPaused && game->wordIndex > 0) {
            footstepTimer = 0.0f;
            SpawnFootstep(game, (Vector2){game->sisyphusPos.x, game->sisyphusPos.y + 18});
        }
    }
}

static int SplitDialogueLines(const char* src, char outLines[MAX_DIALOG_LINES][MAX_DIALOG_LINE_LEN]) {
    int count = 0;
    int len = (int)strlen(src);
    int start = 0;

    for (int i = 0; i <= len && count < MAX_DIALOG_LINES; i++) {
        if (src[i] == '\n' || src[i] == '\0') {
            int segLen = i - start;
            while (segLen > 0 && (src[start] == '\r' || src[start] == '\n' || src[start] == ' ')) {
                start++;
                segLen--;
            }
            while (segLen > 0 && (src[start + segLen - 1] == '\r' || src[start + segLen - 1] == '\n' || src[start + segLen - 1] == ' ')) {
                segLen--;
            }
            if (segLen > 0) {
                if (segLen >= MAX_DIALOG_LINE_LEN) segLen = MAX_DIALOG_LINE_LEN - 1;
                memcpy(outLines[count], src + start, segLen);
                outLines[count][segLen] = '\0';
                count++;
            }
            start = i + 1;
        }
    }

    return count;
}

static PortraitType DetectPortraitFromLine(const char* line) {
    if (strncmp(line, "Sisyphus:", 9) == 0) return PORTRAIT_SISYPHUS;
    if (strncmp(line, "Monster:", 8) == 0) return PORTRAIT_MONSTER;
    if (strncmp(line, "Divine messenger:", 17) == 0) return PORTRAIT_MESSENGER;
    return PORTRAIT_NONE;
}

static void PrepareDialogueSequence(GameData* game, const char* text) {
    game->dialogueLineCount = SplitDialogueLines(text, game->dialogueLines);
    game->dialogueCurrentLine = 0;
    game->dialogueVisibleChars = 0;
    game->dialogueTypeTimer = 0.0f;
    game->dialogueTransition = 1.0f;
    game->dialoguePortrait = (game->dialogueLineCount > 0) ? DetectPortraitFromLine(game->dialogueLines[0]) : PORTRAIT_NONE;
}

static void AdvanceDialogueLine(GameData* game) {
    if (game->dialogueCurrentLine + 1 < game->dialogueLineCount) {
        game->dialogueCurrentLine++;
        game->dialogueVisibleChars = 0;
        game->dialogueTypeTimer = 0.0f;
        game->dialoguePortrait = DetectPortraitFromLine(game->dialogueLines[game->dialogueCurrentLine]);
    }
}

static void StartFreshGame(GameData* game) {
    InitGameplayValues(game);
    LoadWordList(game);
    SwitchDifficultyIfNeeded(game);
    SpawnNewWord(game);
}

static void UpdateGameCover(GameData* game, GameState* state) {
    if (game->bgmCover.stream.buffer && !IsMusicStreamPlaying(game->bgmCover)) {
        StopMusicStream(game->bgmGame);
        StopMusicStream(game->bgmStory);
        PlayMusicStream(game->bgmCover);
    }

    if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
        Vector2 mouse = GetMousePosition();
        Rectangle btnStart = {SCREEN_WIDTH / 2 - 150, SCREEN_HEIGHT / 2 + 50, 300, 60};
        Rectangle btnSettings = {SCREEN_WIDTH / 2 - 150, SCREEN_HEIGHT / 2 + 120, 300, 60};
        Rectangle btnQuit = {SCREEN_WIDTH / 2 - 150, SCREEN_HEIGHT / 2 + 190, 300, 60};

        if (CheckCollisionPointRec(mouse, btnStart)) {
            StartFreshGame(game);
            PrepareDialogueSequence(game, game->introLines[0]);
            *state = GAME_STATE_INTRO;
        } else if (CheckCollisionPointRec(mouse, btnSettings)) {
            *state = GAME_STATE_SETTINGS;
        } else if (CheckCollisionPointRec(mouse, btnQuit)) {
            CloseWindow();
        }
    }
}

static void UpdateGameSettings(GameData* game, GameState* state) {
    float dt = GetFrameTime();
    static float volumeTimer = 0.0f;
    volumeTimer += dt;

    if (IsKeyDown(KEY_LEFT) && volumeTimer >= 0.08f) {
        game->volume -= 0.05f;
        if (game->volume < 0.0f) game->volume = 0.0f;
        volumeTimer = 0.0f;
    }
    if (IsKeyDown(KEY_RIGHT) && volumeTimer >= 0.08f) {
        game->volume += 0.05f;
        if (game->volume > 1.0f) game->volume = 1.0f;
        volumeTimer = 0.0f;
    }

    SetSoundVolume(game->typingSound, game->volume);
    SetSoundVolume(game->errorSound, game->volume);
    SetMusicVolume(game->bgmCover, game->volume);
    SetMusicVolume(game->bgmGame, game->volume);
    SetMusicVolume(game->bgmStory, game->volume);

    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_KP_ENTER)) {
        *state = GAME_STATE_COVER;
    }
}

static void UpdateDialogueTyping(GameData* game, float dt) {
    if (game->dialogueTransition > 0.0f) {
        game->dialogueTransition -= dt * 2.2f;
        if (game->dialogueTransition < 0.0f) game->dialogueTransition = 0.0f;
    }

    if (game->dialogueLineCount <= 0) return;

    const char* line = game->dialogueLines[game->dialogueCurrentLine];
    int totalLen = (int)strlen(line);

    if (game->dialogueVisibleChars < totalLen) {
        game->dialogueTypeTimer += dt;
        while (game->dialogueTypeTimer >= 0.02f && game->dialogueVisibleChars < totalLen) {
            game->dialogueTypeTimer -= 0.02f;
            game->dialogueVisibleChars++;
        }
    }
}

static void UpdateGameIntro(GameData* game, GameState* state) {
    float dt = GetFrameTime();

    if (game->bgmStory.stream.buffer && !IsMusicStreamPlaying(game->bgmStory)) {
        StopMusicStream(game->bgmCover);
        StopMusicStream(game->bgmGame);
        PlayMusicStream(game->bgmStory);
    }

    UpdateDialogueTyping(game, dt);

    bool advance = IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    if (advance) {
        const char* line = game->dialogueLines[game->dialogueCurrentLine];
        int totalLen = (int)strlen(line);

        if (game->dialogueVisibleChars < totalLen) {
            game->dialogueVisibleChars = totalLen;
        } else {
            game->introLineIndex++;
            if (game->introLineIndex >= INTRO_LINE_COUNT) {
                StopMusicStream(game->bgmStory);
                if (game->bgmGame.stream.buffer) PlayMusicStream(game->bgmGame);
                *state = GAME_STATE_PLAYING;
            } else {
                PrepareDialogueSequence(game, game->introLines[game->introLineIndex]);
            }
        }
    }
}

static void OpenStory(GameData* game, int nodeIndex, GameState* state) {
    if (nodeIndex < 0 || nodeIndex >= STORY_NODE_COUNT) return;
    game->activeStoryNode = nodeIndex;
    PrepareDialogueSequence(game, game->storyNodes[nodeIndex].text);
    PushMonsterBack(game, 140.0f);
    StopMusicStream(game->bgmGame);
    if (game->bgmStory.stream.buffer) PlayMusicStream(game->bgmStory);
    *state = GAME_STATE_STORY;
}

static bool EndingUsesSummitScene(EndingType e) {
    return e == ENDING_FINAL_FAILURE ||
           e == ENDING_SURRENDER ||
           e == ENDING_ACCEPTANCE ||
           e == ENDING_ENDLESS_CYCLE ||
           e == ENDING_DEFIANCE;
}

static void UpdateGamePlaying(GameData* game, GameState* state, float dt) {
    if (IsKeyPressed(KEY_TAB)) game->isPaused = !game->isPaused;
    if (game->isPaused) return;

    game->gameTime += dt;

    int key = GetCharPressed();
    while (key > 0) {
        if (key >= 32 && key <= 125 && game->wordIndex < (int)strlen(game->currentWord)) {
            if (!game->isGameStarted) {
                game->isGameStarted = true;
                game->isDemonActivated = true;
                StopMusicStream(game->bgmCover);
                if (!IsMusicStreamPlaying(game->bgmGame)) PlayMusicStream(game->bgmGame);
            }

            char c = (char)tolower(key);
            if (c == game->currentWord[game->wordIndex]) {
                game->inputBuffer[game->wordIndex++] = c;
                game->correctTyped++;
                game->totalTyped++;

                game->sisyphusPos.y -= 10.f;
                game->stonePos.y -= 10.f;

                int tileY = (int)(game->sisyphusPos.y / TILE_SIZE);
                int targetX = FindNearestStairXForRow(game, tileY, game->sisyphusPos.x);
                if (targetX >= 0) {
                    float targetPx = targetX * TILE_SIZE + TILE_SIZE * 0.50f;
                    game->sisyphusPos.x = Lerp(game->sisyphusPos.x, targetPx, 0.22f);
                    game->stonePos.x = game->sisyphusPos.x + 88.0f;
                }

                if (game->wordIndex >= (int)strlen(game->currentWord)) {
                    SpawnNewWord(game);
                }
            } else {
                game->totalTyped++;
            }
        }
        key = GetCharPressed();
    }

    ApplytileEffect(game, dt);
    UpdateParticles(game, dt);

    if (game->isDemonActivated) {
        Vector2 dir = Vector2Subtract(game->sisyphusPos, game->demonPos);
        float len = Vector2Length(dir);
        if (len > 1.0f) {
            dir = Vector2Normalize(dir);
            game->demonPos = Vector2Add(game->demonPos, Vector2Scale(dir, 38.0f * dt));
        }
    }

    if (CheckDemonCatch(game) && game->correctTyped > 20) {
        game->isDemonCatch = true;
        if (game->chosenEnding == ENDING_NONE) game->chosenEnding = ENDING_EARLY_FAILURE;
        *state = GAME_STATE_GAMEOVER;
        return;
    }

    RecycleMapIfNeeded(game);
    SwitchDifficultyIfNeeded(game);

    for (int i = 0; i < STORY_NODE_COUNT; i++) {
        if (game->storyNodes[i].triggerWordCount >= 0 &&
            !game->storyNodes[i].triggered &&
            game->correctTyped >= game->storyNodes[i].triggerWordCount) {
            game->storyNodes[i].triggered = true;
            OpenStory(game, i, state);
            return;
        }
    }

    if (game->correctTyped >= TOTAL_TARGET) {
        if (game->chosenEnding == ENDING_NONE) game->chosenEnding = ENDING_ACCEPTANCE;

        if (!game->storyNodes[9].triggered && EndingUsesSummitScene(game->chosenEnding)) {
            game->storyNodes[9].triggered = true;
            OpenStory(game, 9, state);
            return;
        }

        *state = GAME_STATE_GAMEOVER;
        return;
    }

    game->progressBar.width = ((float)(SCREEN_WIDTH - 100) * game->correctTyped) / (float)TOTAL_TARGET;
    game->camera.target = Vector2Lerp(game->camera.target, game->sisyphusPos, 0.08f);

    UpdateAnimation(&game->sisyphusIdle, dt);
    UpdateAnimation(&game->sisyphusPush, dt);
    UpdateAnimation(&game->sisyphusStruggle, dt);
    UpdateAnimation(&game->demonIdle, dt);
    UpdateAnimation(&game->demonChase, dt);
}


static void ResolveStoryChoice(GameData* game, int choiceIndex, GameState* state) {
    if (game->activeStoryNode < 0) return;

    StoryNode* node = &game->storyNodes[game->activeStoryNode];
    if (choiceIndex < 0 || choiceIndex >= node->choiceCount) return;

    if (node->setEnding[choiceIndex] != ENDING_NONE) {
        game->chosenEnding = node->setEnding[choiceIndex];
    }

    // Immediate early failure: 3 -> 3.2
    if (game->activeStoryNode == 3 && choiceIndex == 1) {
        game->chosenEnding = ENDING_EARLY_FAILURE;
        game->isDemonCatch = false;
        StopMusicStream(game->bgmStory);
        *state = GAME_STATE_GAMEOVER;
        return;
    }

    int next = node->nextNode[choiceIndex];

    // 100-character choice finished: store path, return to gameplay
    if (node->triggerWordCount == 100) {
        game->activeStoryNode = -1;
        PushMonsterBack(game, 120.0f);
        StopMusicStream(game->bgmStory);
        if (game->bgmGame.stream.buffer) PlayMusicStream(game->bgmGame);
        *state = GAME_STATE_PLAYING;
        return;
    }

    // 250-character choice finished: either early-failure already handled, or store next route and return to gameplay
    if (node->triggerWordCount == 250) {
        game->activeStoryNode = -1;
        PushMonsterBack(game, 120.0f);
        StopMusicStream(game->bgmStory);
        if (game->bgmGame.stream.buffer) PlayMusicStream(game->bgmGame);
        *state = GAME_STATE_PLAYING;
        return;
    }

    // 400-character choice finished: ending is now locked, return to gameplay until 500
    if (node->triggerWordCount == 400) {
        game->activeStoryNode = -1;
        PushMonsterBack(game, 120.0f);
        StopMusicStream(game->bgmStory);
        if (game->bgmGame.stream.buffer) PlayMusicStream(game->bgmGame);
        *state = GAME_STATE_PLAYING;
        return;
    }

    // 500-character summit node: now go to ending screen
    if (node->triggerWordCount == 500) {
        if (game->chosenEnding == ENDING_NONE) game->chosenEnding = ENDING_ACCEPTANCE;
        StopMusicStream(game->bgmStory);
        *state = GAME_STATE_GAMEOVER;
        return;
    }

    // fallback
    if (next >= 0) {
        game->activeStoryNode = next;
        PrepareDialogueSequence(game, game->storyNodes[next].text);
        PushMonsterBack(game, 120.0f);
        return;
    }

    game->activeStoryNode = -1;
    PushMonsterBack(game, 120.0f);
    StopMusicStream(game->bgmStory);
    if (game->bgmGame.stream.buffer) PlayMusicStream(game->bgmGame);
    *state = GAME_STATE_PLAYING;
}

static void UpdateGameStory(GameData* game, GameState* state) {
    float dt = GetFrameTime();

    if (game->activeStoryNode < 0) {
        *state = GAME_STATE_PLAYING;
        return;
    }

    UpdateDialogueTyping(game, dt);

    StoryNode* node = &game->storyNodes[game->activeStoryNode];
    bool lineFinished = (game->dialogueLineCount > 0) &&
                        (game->dialogueVisibleChars >= (int)strlen(game->dialogueLines[game->dialogueCurrentLine]));
    bool onLastLine = (game->dialogueCurrentLine >= game->dialogueLineCount - 1);
    bool canChoose = lineFinished && onLastLine;

    if (!canChoose) {
        bool advance = IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
        if (advance) {
            const char* line = game->dialogueLines[game->dialogueCurrentLine];
            int totalLen = (int)strlen(line);

            if (game->dialogueVisibleChars < totalLen) {
                game->dialogueVisibleChars = totalLen;
            } else {
                AdvanceDialogueLine(game);
            }
        }
        return;
    }

    if (node->choiceCount > 0) {
        if (IsKeyPressed(KEY_ONE)) ResolveStoryChoice(game, 0, state);
        if (IsKeyPressed(KEY_TWO)) ResolveStoryChoice(game, 1, state);
        if (IsKeyPressed(KEY_THREE)) ResolveStoryChoice(game, 2, state);
        if (IsKeyPressed(KEY_FOUR)) ResolveStoryChoice(game, 3, state);
    }
}

static void UpdateGameOver(GameData* game, GameState* state) {
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
        StopMusicStream(game->bgmGame);
        StopMusicStream(game->bgmStory);
        if (game->bgmCover.stream.buffer) PlayMusicStream(game->bgmCover);
        *state = GAME_STATE_COVER;
    }
}

static void DrawBackgroundFullscreen(Texture2D tex) {
    if (tex.id != 0) {
        DrawTexturePro(tex,
            (Rectangle){0, 0, (float)tex.width, (float)tex.height},
            (Rectangle){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT},
            (Vector2){0, 0}, 0, WHITE);
    } else {
        ClearBackground(DARKGRAY);
    }
}

static void DrawGameCover(GameData* game) {
    DrawBackgroundFullscreen(game->coverImg);

    const char* title = "Sisyphus Climb";
    int fontSize = 80;
    int tx = SCREEN_WIDTH / 2 - MeasureText(title, fontSize) / 2;
    DrawText(title, tx + 3, 143, fontSize, BLACK);
    DrawText(title, tx, 140, fontSize, GOLD);

    Rectangle btnStart = {SCREEN_WIDTH/2 - 150, SCREEN_HEIGHT/2 + 50, 300, 60};
    Rectangle btnSettings = {SCREEN_WIDTH/2 - 150, SCREEN_HEIGHT/2 + 120, 300, 60};
    Rectangle btnQuit = {SCREEN_WIDTH/2 - 150, SCREEN_HEIGHT/2 + 190, 300, 60};

    Vector2 mouse = GetMousePosition();
    DrawRectangleRounded(btnStart, 0.2f, 10, CheckCollisionPointRec(mouse, btnStart) ? RED : MAROON);
    DrawRectangleRounded(btnSettings, 0.2f, 10, CheckCollisionPointRec(mouse, btnSettings) ? RED : MAROON);
    DrawRectangleRounded(btnQuit, 0.2f, 10, CheckCollisionPointRec(mouse, btnQuit) ? RED : MAROON);

    DrawText("Start Game", btnStart.x + 70, btnStart.y + 15, 28, WHITE);
    DrawText("Settings", btnSettings.x + 85, btnSettings.y + 15, 28, WHITE);
    DrawText("Quit", btnQuit.x + 115, btnQuit.y + 15, 28, WHITE);
}

static void DrawGameSettings(GameData* game) {
    DrawBackgroundFullscreen(game->bgImg);

    DrawText("Game Setting", SCREEN_WIDTH/2 - 150, 120, 50, WHITE);
    DrawText("Volume: use LEFT / RIGHT", SCREEN_WIDTH/2 - 180, 280, 30, RAYWHITE);
    DrawRectangle(SCREEN_WIDTH/2 - 200, 350, 400, 34, LIGHTGRAY);
    DrawRectangle(SCREEN_WIDTH/2 - 200, 350, (int)(400 * game->volume), 34, GREEN);
    DrawText(TextFormat("Volume %.0f%%", game->volume * 100), SCREEN_WIDTH/2 - 70, 395, 26, WHITE);
    DrawText("Press Enter or Esc to return", SCREEN_WIDTH/2 - 170, 500, 26, WHITE);
}

static void DrawPortrait(GameData* game, PortraitType portrait, Rectangle dest) {
    Animation* anim = NULL;
    Color fallback = LIGHTGRAY;

    switch (portrait) {
        case PORTRAIT_SISYPHUS: anim = &game->sisyphusIdle; fallback = BLUE; break;
        case PORTRAIT_MONSTER:  anim = &game->demonIdle; fallback = RED; break;
        case PORTRAIT_MESSENGER: anim = &game->demonIdle; fallback = ORANGE; break;
        default: break;
    }

    if (anim && anim->spriteSheet.id != 0) {
        Rectangle src = GetCurrentFrameRect(anim);
        DrawTexturePro(anim->spriteSheet, src, dest, (Vector2){0, 0}, 0, WHITE);
    } else {
        DrawRectangleRounded(dest, 0.1f, 8, fallback);
    }
}

static void DrawWrappedTextInRect(const char* text, Rectangle rect, int fontSize, Color color, float lineSpacing) {
    if (!text || text[0] == '\0') return;

    Font font = GetFontDefault();
    float x = rect.x;
    float y = rect.y;
    float maxWidth = rect.width;
    char line[1024] = {0};
    char word[256] = {0};
    int wi = 0;

    for (int i = 0;; i++) {
        char ch = text[i];
        bool end = (ch == '\0');
        bool split = (ch == ' ' || ch == '\n' || end);

        if (!split && wi < (int)sizeof(word) - 1) {
            word[wi++] = ch;
            word[wi] = '\0';
        }

        if (split) {
            if (wi > 0) {
                char candidate[1024];
                if (line[0] == '\0') snprintf(candidate, sizeof(candidate), "%s", word);
                else snprintf(candidate, sizeof(candidate), "%s %s", line, word);

                Vector2 size = MeasureTextEx(font, candidate, (float)fontSize, 1.0f);
                if (size.x > maxWidth && line[0] != '\0') {
                    DrawText(line, (int)x, (int)y, fontSize, color);
                    y += fontSize + lineSpacing;
                    snprintf(line, sizeof(line), "%s", word);
                } else {
                    snprintf(line, sizeof(line), "%s", candidate);
                }

                wi = 0;
                word[0] = '\0';
            }

            if (ch == '\n') {
                if (line[0] != '\0') {
                    DrawText(line, (int)x, (int)y, fontSize, color);
                    y += fontSize + lineSpacing;
                    line[0] = '\0';
                } else {
                    y += fontSize + lineSpacing;
                }
            }

            if (end) break;
        }
    }

    if (line[0] != '\0') {
        DrawText(line, (int)x, (int)y, fontSize, color);
    }
}

static void DrawDialogueLayer(GameData* game, const char* title, bool showChoices, const StoryNode* node) {
    DrawBackgroundFullscreen(game->bgImg);
    DrawRectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, Fade(BLACK, 0.48f));

    if (game->dialogueTransition > 0.0f) {
        DrawRectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, Fade(BLACK, game->dialogueTransition));
    }

    Rectangle portraitBox = {70, 350, 210, 300};
    Rectangle textBox = {250, 350, SCREEN_WIDTH - 300, 290};

    DrawRectangleRounded(portraitBox, 0.08f, 12, Fade(BLACK, 0.60f));
    DrawRectangleLinesEx(portraitBox, 3, GOLD);
    DrawRectangleRounded(textBox, 0.04f, 12, Fade(DARKBROWN, 0.92f));
    DrawRectangleLinesEx(textBox, 3, GOLD);

    DrawText(title, 80, 65, 36, GOLD);
    DrawPortrait(game, game->dialoguePortrait, (Rectangle){85, 375, 180, 235});

    if (game->dialogueLineCount > 0) {
        const char* fullLine = game->dialogueLines[game->dialogueCurrentLine];
        int n = game->dialogueVisibleChars;
        int total = (int)strlen(fullLine);
        if (n < 0) n = 0;
        if (n > total) n = total;

        char shown[512] = {0};
        strncpy(shown, fullLine, (size_t)n);
        shown[n] = '\0';

        DrawWrappedTextInRect(shown, (Rectangle){275, 382, textBox.width - 50, 170}, 24, RAYWHITE, 8.0f);

        bool lastLine = (game->dialogueCurrentLine >= game->dialogueLineCount - 1);
        bool lineDone = (game->dialogueVisibleChars >= total);

        if (!showChoices || !lastLine || !lineDone) {
            DrawText("SPACE / ENTER / Click to continue", 275, 600, 20, SKYBLUE);
        }
    }

    if (showChoices && node != NULL) {
        int startY = 458;
        for (int i = 0; i < node->choiceCount; i++) {
            Rectangle choiceBox = {275, (float)(startY + i * 52), textBox.width - 50, 42};
            DrawRectangleRounded(choiceBox, 0.16f, 10, Fade(BLACK, 0.55f));
            DrawRectangleLinesEx(choiceBox, 2, (i % 2 == 0) ? SKYBLUE : ORANGE);
            DrawWrappedTextInRect(TextFormat("%d. %s", i + 1, node->choices[i]),
                                  (Rectangle){choiceBox.x + 10, choiceBox.y + 8, choiceBox.width - 20, choiceBox.height - 8},
                                  18, RAYWHITE, 4.0f);
        }
    }
}

static void DrawGameIntro(GameData* game) {
    DrawDialogueLayer(game, "Prologue", false, NULL);
}

static void DrawGamePlaying(GameData* game) {
    DrawBackgroundFullscreen(game->bgImg);

    BeginMode2D(game->camera);

    int centerY = (int)(game->sisyphusPos.y / TILE_SIZE);
    int fromY = centerY - 12;
    int toY = centerY + 12;
    if (fromY < 0) fromY = 0;
    if (toY >= MAP_HEIGHT) toY = MAP_HEIGHT - 1;

    for (int y = fromY; y <= toY; y++) {
        for (int x = 0; x < MAP_WIDTH; x++) {
            int tileType = game->tileMap[y][x];
            if (!IsStairTile(tileType)) continue;

            Texture2D tex = game->tileTextures[tileType];
            if (tex.id == 0) continue;

            DrawTexturePro(
                tex,
                (Rectangle){0, 0, (float)tex.width, (float)tex.height},
                (Rectangle){x * TILE_SIZE - 12.0f, y * TILE_SIZE + game->totalMapScrollY - 14.0f, DRAW_TILE_SIZE, DRAW_TILE_SIZE},
                (Vector2){0, 0}, 0, WHITE
            );
        }
    }

    Animation* sa = game->isDemonCatch ? &game->sisyphusStruggle :
                    (game->wordIndex > 0 ? &game->sisyphusPush : &game->sisyphusIdle);
    if (sa && sa->spriteSheet.id != 0) {
        Rectangle sr = GetCurrentFrameRect(sa);
        DrawTexturePro(sa->spriteSheet, sr,
            (Rectangle){game->stonePos.x - 112, game->stonePos.y - 112, 92, 120},
            (Vector2){0, 0}, 0, WHITE);
    } else {
        DrawRectangle((int)(game->stonePos.x - 25), (int)(game->stonePos.y - 60), 50, 80, BLUE);
    }

    if (game->stoneImg.id != 0) {
    DrawTexturePro(game->stoneImg,
        (Rectangle){0, 0, (float)game->stoneImg.width, (float)game->stoneImg.height},
        (Rectangle){game->stonePos.x - 165, game->stonePos.y - 195, 280, 280},
        (Vector2){0, 0}, 0, WHITE);
    }

    Animation* da = (Vector2Distance(game->demonPos, game->sisyphusPos) < 250.0f) ? &game->demonChase : &game->demonIdle;
    if (da && da->spriteSheet.id != 0) {
        Rectangle dr = GetCurrentFrameRect(da);
        DrawTexturePro(da->spriteSheet, dr,
            (Rectangle){game->demonPos.x - 38, game->demonPos.y - 90, 76, 100},
            (Vector2){0, 0}, 0, WHITE);
    } else {
        DrawRectangle((int)(game->demonPos.x - 20), (int)(game->demonPos.y - 45), 40, 60, RED);
    }

    EndMode2D();

    DrawParticles(game);

    if (game->uiBarImg.id != 0) DrawTexture(game->uiBarImg, 50, 30, WHITE);
    DrawRectangleRounded((Rectangle){50, 30, SCREEN_WIDTH - 100, 24}, 0.2f, 8, Fade(BLACK, 0.4f));
    DrawRectangleRounded(game->progressBar, 0.2f, 8, GREEN);

    DrawText(TextFormat("Progress: %d/%d", game->correctTyped, TOTAL_TARGET), 60, 64, 20, WHITE);
    DrawText(TextFormat("Time: %.1fs", game->gameTime), SCREEN_WIDTH - 180, 64, 20, WHITE);

    int wordX = SCREEN_WIDTH / 2 - MeasureText(game->currentWord, 42) / 2;
    DrawText(game->currentWord, wordX, 135, 42, RED);
    DrawText(game->inputBuffer, wordX, 135, 42, BLUE);

    Rectangle pauseBtn = {SCREEN_WIDTH - 125, 20, 100, 40};
    DrawRectangleRounded(pauseBtn, 0.2f, 10, YELLOW);
    DrawText("PAUSE", (int)pauseBtn.x + 15, (int)pauseBtn.y + 10, 20, BLACK);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), pauseBtn)) {
        game->isPaused = !game->isPaused;
    }

    if (game->isPaused) {
        DrawRectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, Fade(BLACK, 0.72f));
        DrawText("Paused", SCREEN_WIDTH/2 - 70, SCREEN_HEIGHT/2 - 40, 50, RAYWHITE);
        DrawText("Press TAB or click PAUSE to continue", SCREEN_WIDTH/2 - 210, SCREEN_HEIGHT/2 + 20, 24, RAYWHITE);
    }
}

static void DrawGameStory(GameData* game) {
    StoryNode* node = &game->storyNodes[game->activeStoryNode];

    bool totalReady = false;
    if (game->dialogueLineCount > 0) {
        const char* line = game->dialogueLines[game->dialogueCurrentLine];
        totalReady = (game->dialogueCurrentLine >= game->dialogueLineCount - 1) &&
                     (game->dialogueVisibleChars >= (int)strlen(line));
    }

    DrawDialogueLayer(game, "Dialogue", totalReady, node);
}

static const char* GetEndingTitle(EndingType e) {
    switch (e) {
        case ENDING_EARLY_FAILURE: return "Ending 1 - Early Failure";
        case ENDING_FINAL_FAILURE: return "Ending 2 - Final Failure";
        case ENDING_SURRENDER: return "Ending 3 - Surrender";
        case ENDING_ACCEPTANCE: return "Ending 4 - Acceptance";
        case ENDING_ENDLESS_CYCLE: return "Ending 5 - Endless Cycle";
        case ENDING_DEFIANCE: return "Ending 6 - Defiance";
        default: return "Ending";
    }
}

static const char* GetEndingText(EndingType e) {
    switch (e) {
        case ENDING_EARLY_FAILURE:
            return "Sisyphus lets go of the stone. It slips from his hands and disappears into the fog below. The monster laughs beside him as he walks back down the mountain, emptied of strength and hope. At the bottom, the stone waits again. He closes his eyes. He let go of the stone. He let go of hope. The mountain won. And Sisyphus was lost forever.";

        case ENDING_FINAL_FAILURE:
            return "Sisyphus collapses and the stone rolls away from him. The monster grows larger, darker, until it towers above him and wraps him in shadow. He does not resist. He does not fight. Despair consumed him. The stone fell. The mountain remained. And Sisyphus was never seen again.";

        case ENDING_SURRENDER:
            return "Sisyphus steps back from the stone and watches it fall. The monster calls it freedom, but he is no longer sure what freedom means. He returns to the bottom and places his hands on the stone without pushing. He surrendered to fate. The stone fell. He stood at the bottom. And for the first time... he did not push.";

        case ENDING_ACCEPTANCE:
            return "The stone trembles, and Sisyphus sits beside it in silence. He accepts that it may fall. He accepts that the climb may begin again. But this moment on the summit is his, and that is enough. The monster fades, unable to understand his peace. He accepted the struggle. The stone fell. He climbed again. And this time... he was at peace.";

        case ENDING_ENDLESS_CYCLE:
            return "The stone does not simply fall. It grows. It stretches into the foundation of another mountain, taller than the one before. The summit becomes the beginning of a new ascent. The monster laughs, stronger than ever. The climb was never meant to end. The stone became a mountain. Sisyphus placed his hands on the stone. And began again. Forever.";

        case ENDING_DEFIANCE:
            return "The stone trembles, then becomes still. The wind stops. The fog breaks apart. The monster recoils as if the curse itself has failed. Sisyphus stands tall before it and chooses freedom over fate. He defied fate. The stone stayed. The mountain remained. And Sisyphus was free.";

        default:
            return "No ending selected.";
    }
}

static void DrawGameOver(GameData* game) {
    DrawBackgroundFullscreen(game->bgImg);
    DrawRectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, Fade(BLACK, 0.58f));

    float accuracy = game->totalTyped > 0 ? ((float)game->correctTyped / (float)game->totalTyped) * 100.0f : 0.0f;

    DrawText(GetEndingTitle(game->chosenEnding), 100, 110, 42, GOLD);
    DrawWrappedTextInRect(GetEndingText(game->chosenEnding), (Rectangle){100, 210, SCREEN_WIDTH - 200, 160}, 28, RAYWHITE, 8.0f);
    DrawText(TextFormat("Time: %.1fs", game->gameTime), 100, 430, 28, RAYWHITE);
    DrawText(TextFormat("Accuracy: %.1f%%", accuracy), 100, 470, 28, RAYWHITE);
    DrawText(TextFormat("Correct Typed: %d", game->correctTyped), 100, 510, 28, RAYWHITE);
    DrawText("Press Enter / Space / Click to return to cover", 100, 610, 26, SKYBLUE);
}

int main(void) {
    ChangeDirectory(GetApplicationDirectory());
    InitWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "Sisyphus Climb");
    SetTargetFPS(60);
    MaximizeWindow();

    InitAudioDevice();
    srand((unsigned int)time(NULL));

    GameData game;
    InitGameData(&game);
    LoadGameResources(&game);
    LoadWordList(&game);
    SwitchDifficultyIfNeeded(&game);
    SpawnNewWord(&game);

    GameState currentState = GAME_STATE_COVER;

    while (!WindowShouldClose()) {
        float deltaTime = GetFrameTime();

        if (game.bgmCover.stream.buffer) UpdateMusicStream(game.bgmCover);
        if (game.bgmGame.stream.buffer) UpdateMusicStream(game.bgmGame);
        if (game.bgmStory.stream.buffer) UpdateMusicStream(game.bgmStory);

        switch (currentState) {
            case GAME_STATE_COVER:    UpdateGameCover(&game, &currentState); break;
            case GAME_STATE_SETTINGS: UpdateGameSettings(&game, &currentState); break;
            case GAME_STATE_INTRO:    UpdateGameIntro(&game, &currentState); break;
            case GAME_STATE_PLAYING:  UpdateGamePlaying(&game, &currentState, deltaTime); break;
            case GAME_STATE_STORY:    UpdateGameStory(&game, &currentState); break;
            case GAME_STATE_GAMEOVER: UpdateGameOver(&game, &currentState); break;
            default: break;
        }

        BeginDrawing();
        ClearBackground(BLACK);

        switch (currentState) {
            case GAME_STATE_COVER:    DrawGameCover(&game); break;
            case GAME_STATE_SETTINGS: DrawGameSettings(&game); break;
            case GAME_STATE_INTRO:    DrawGameIntro(&game); break;
            case GAME_STATE_PLAYING:  DrawGamePlaying(&game); break;
            case GAME_STATE_STORY:    DrawGameStory(&game); break;
            case GAME_STATE_GAMEOVER: DrawGameOver(&game); break;
            default: break;
        }

        EndDrawing();
    }

    UnloadGameResources(&game);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
