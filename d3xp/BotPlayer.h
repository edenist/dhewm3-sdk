#ifndef __BOTPLAYER_H__
#define __BOTPLAYER_H__

class idPlayer;

#define MAX_BOTS 16

// ============================================================================
// Item Discovery System
// ============================================================================

enum botItemCategory_t {
    BOTITEM_NONE,
    BOTITEM_WEAPON,
    BOTITEM_AMMO,
    BOTITEM_HEALTH,
    BOTITEM_ARMOR,
    BOTITEM_POWERUP
};

struct knownItem_t {
    bool            valid;
    idVec3          position;
    int             areaNum;
    idStr           classname;
    botItemCategory_t category;
    int             lastSeenTime;
    int             lastVisitedTime;
    bool            wasAvailable;
};

// ============================================================================
// Weapon Info
// ============================================================================

struct botWeaponInfo_t {
    int             slot;
    const char*     name;
    float           ratingClose;
    float           ratingMid;
    float           ratingFar;
    bool            dangerous;
};

enum botWeaponTestState_t {
    BWTS_OFF = 0,
    BWTS_SETUP_SWITCH_TEST,
    BWTS_SWITCH_TO_PISTOL,
    BWTS_WAIT_FOR_PISTOL,
    BWTS_SWITCH_TO_MG,
    BWTS_WAIT_FOR_MG,
    BWTS_FIRE_MG,
    BWTS_WAIT_AFTER_FIRE,
    BWTS_RELOAD_MG,
    BWTS_WAIT_RELOAD_MG,
    BWTS_POST_RELOAD_SETTLE,
    BWTS_SWITCH_TO_PISTOL_AFTER_DRY,
    BWTS_WAIT_FOR_PISTOL_AFTER_DRY,
    BWTS_SWITCH_TO_PLASMA,
    BWTS_WAIT_FOR_PLASMA,
    BWTS_FIRE_PLASMA,
    BWTS_WAIT_AFTER_FIRE2,
    BWTS_RELOAD_PLASMA,
    BWTS_WAIT_RELOAD_PLASMA,
    BWTS_PRE_SWITCH_SETTLE,
    BWTS_CHECK_MG_RESULT,
    BWTS_RELOAD_WAIT,
    BWTS_DRY_FALLBACK_TO_PISTOL
};

// ============================================================================
// idBotPlayer
// ============================================================================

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
    // Navigation
    void        InitAAS();
    void        UpdateMovementAAS();
    void        UpdateMovement();
    void        PickNewGoal();
    bool        CheckBlocked();
    bool        CheckStuck();
    void        RecoverFromStuck();

    // Combat (sets state vars — does NOT write usercmd)
    void        UpdateCombat();
    idPlayer*   FindEnemy();
    bool        HasLineOfSight( idPlayer* target );
    bool        IsValidEnemy( idPlayer* target );
    void        AimAtTarget( idPlayer* target );
    void        ComputeCombatMovement();

    // Awareness and threat assessment
    void        UpdateDamageAwareness();
    float       ScoreThreat( idPlayer* target );

    // Item discovery
    void        ScanForItems();
    botItemCategory_t CategorizeItem( const char* classname );
    int         RememberItem( idEntity* ent );
    int         FindKnownItem( const idVec3& pos );

    // Weapon management
    void        UpdateWeaponSelection();
    float       RateWeapon( int slot, float distToEnemy );
    bool        HasWeapon( int slot );
    int         PickFallbackWeapon();
    bool        CurrentWeaponReloadable();
    bool        CurrentWeaponDry();
    void        UpdateWeaponTest();    

    int         clientNum;
    idStr       name;
    bool        active;
    idPlayer*   player;

    // Wandering state (non-AAS fallback)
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
    idVec3      lastPosition;
    int         lastMoveCheckTime;
    int         stuckCounter;
    int         stuckRecoveryUntil;
    int         stuckRecoveryDir;

    // Per-frame navigation output
    float       navYaw;
    float       navMoveScale;
    int         navSideMove;
    bool        navJump;

    // Combat state
    idPlayer*   currentEnemy;
    int         enemyScanTime;
    int         lastFireTime;
    float       aimYaw;
    float       aimPitch;
    bool        canSeeEnemy;
    int         enemyLostTime;
    bool        wantFire;
    int         ceasefireUntil;
    int         consecutiveFireFrames;

    // Burst fire control
    int         burstShotsFired;
    int         burstCooldownUntil;
    bool        wasFiringLastFrame;     // per-bot tracking for fire log

    // Per-frame combat movement output
    int         combatForwardMove;
    int         combatSideMove;

    // Combat movement state
    int         strafeDir;
    int         nextStrafeChange;

    // Damage awareness
    int         lastKnownHealth;
    int         lastDamageTime;
    int         damageTakenRecently;
    bool        takingFire;
    int         takingFireUntil;

    static const int MAX_TRACKED_ATTACKERS = 4;
    struct attackerInfo_t {
        int     clientNum;
        int     lastHitTime;
        int     totalDamage;
    };
    attackerInfo_t  recentAttackers[MAX_TRACKED_ATTACKERS];

    // Item discovery
    static const int MAX_KNOWN_ITEMS = 64;
    knownItem_t knownItems[MAX_KNOWN_ITEMS];
    int         numKnownItems;
    int         nextItemScanTime;

    // Weapon management
    int         desiredWeapon;
    int         nextWeaponCheckTime;
    bool    reloadPending;
    int     reloadAttemptTime;

    // Weapon test mode
    botWeaponTestState_t weaponTestState;
    int         weaponTestStateTime;
    int         weaponTestLogTime;
    int         weaponTestStartClip;
    int         weaponTestStartTotal;
    void        SetupWeaponTestLoadout();

    // Post-reload quiet-period tracking
    int         weaponTestQuietStartTime;
    int         weaponTestLastObservedClip;
    int         weaponTestLastObservedTotal;
    int         weaponTestLastObservedSlot;

    int         weaponTestQuietSince;
    int         weaponTestLastClip;
    int         weaponTestLastTotal;
    int         weaponTestLastStatus;

    // --- Reload tracking ---
    int  reloadStartClip;
    int  reloadStartTotal;
    int reloadStartTime; 
    int reloadWeaponSlot;
    
    void        DebugPrintWeaponSlots();
};

// ============================================================================
// idBotManager
// ============================================================================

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

#endif /* __BOTPLAYER_H__ */
