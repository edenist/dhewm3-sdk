#ifndef __BOTPLAYER_H__
#define __BOTPLAYER_H__

class idPlayer;
class idAAS;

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
    // Movement
    void        UpdateMovement();           // random wandering fallback
    void        UpdateMovementAAS();        // AAS-based navigation
    void        BuildMoveCmd( float desiredYaw, bool shouldJump = false );
    bool        CheckBlocked();

    // AAS navigation
    void        InitAAS();
    void        PickNewGoal();
    bool        CheckStuck();

    // Basic state
    int         clientNum;
    idStr       name;
    bool        active;
    idPlayer*   player;

    // Movement state
    float       currentYaw;
    float       targetYaw;
    float       turnRate;
    int         nextDirectionChange;
    int         dirChangeInterval;

    // AAS navigation state
    idAAS*      aas;
    idVec3      goalPosition;
    int         goalAreaNum;
    bool        hasGoal;
    int         nextGoalTime;

    // Stuck detection
    idVec3      lastPosition;
    int         lastMoveCheckTime;
    int         stuckCounter;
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

