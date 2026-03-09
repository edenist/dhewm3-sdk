#ifndef __BOTPLAYER_H__
#define __BOTPLAYER_H__

class idPlayer;

#define MAX_BOTS 16

class idBotPlayer {
public:
    idBotPlayer();
    ~idBotPlayer();

    void        Init( int botClientNum, const char* botName );
    void        Think();
    void        Shutdown();
    bool        IsActive() const { return active; }
    int         GetClientNum() const { return clientNum; }
    const char* GetName() const { return name.c_str(); }

private:
    void        UpdateMovement();
    bool        CheckBlocked();

    int         clientNum;
    idStr       name;
    bool        active;
    idPlayer*   player;

    // AI state
    float       currentYaw;         // current facing direction
    float       targetYaw;          // desired facing direction
    float       turnRate;           // degrees per second
    int         nextDirectionChange; // game time to pick a new direction
    int         dirChangeInterval;  // ms between direction changes
    bool        isBlocked;          // hit a wall last frame
};

class idBotManager {
public:
    idBotManager();
    ~idBotManager();

    void        Init();
    void        Shutdown();
    void        Think();
    bool        AddBot( const char* name );
    void        RemoveBot( int clientNum );
    void        RemoveAllBots();
    bool        IsBot( int clientNum ) const;
    int         FindFreeClientSlot() const;

private:
    int         FindFreeBotSlot() const;
    idBotPlayer bots[MAX_BOTS];
    int         numActiveBots;
};

#endif

