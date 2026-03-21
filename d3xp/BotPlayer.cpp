#include "sys/platform.h"
#include "framework/Game.h"
#include "Game_local.h"
#include "BotPlayer.h"
#include "Player.h"
#include "ai/AAS.h"
#include "Item.h"
#include "Weapon.h"
#include "tools/compilers/aas/AASFile.h"

// ============================================================================
// Cvars
// ============================================================================

idCVar bot_showLag( "bot_showLag", "0", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "show lag icon on bots for debugging" );
idCVar bot_combat( "bot_combat", "1", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "enable bot combat AI" );
idCVar bot_aimSkill( "bot_aimSkill", "0.7", CVAR_GAME | CVAR_FLOAT | CVAR_NOCHEAT, "bot aim accuracy 0.0-1.0", 0.0f, 1.0f );
idCVar bot_reactionTime( "bot_reactionTime", "500", CVAR_GAME | CVAR_INTEGER | CVAR_NOCHEAT, "ms delay before bot reacts to new enemy" );
idCVar bot_fov( "bot_fov", "150", CVAR_GAME | CVAR_FLOAT | CVAR_NOCHEAT, "bot field of view in degrees" );
idCVar bot_combatDist( "bot_combatDist", "384", CVAR_GAME | CVAR_FLOAT | CVAR_NOCHEAT, "ideal combat distance from enemy" );
idCVar bot_awareness( "bot_awareness", "3000", CVAR_GAME | CVAR_INTEGER | CVAR_NOCHEAT, "ms of expanded 360 awareness after taking damage" );
idCVar bot_debugFire( "bot_debugFire", "0", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "log bot fire button state changes" );
idCVar bot_weaponTest( "bot_weaponTest", "0", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "run deterministic bot weapon test loop" );

// ============================================================================
// Weapon Table
// ============================================================================

static const botWeaponInfo_t weaponTable[] = {
    {   0,    "fists",           20.0f,  0.0f,   0.0f,   false },
    {   1,    "pistol",          30.0f,  25.0f,  20.0f,  false },
    {   2,    "shotgun",         90.0f,  40.0f,  10.0f,  false },
    {   3,    "machinegun",      50.0f,  70.0f,  50.0f,  false },
    {   4,    "chaingun",        60.0f,  80.0f,  55.0f,  false },
    {   5,    "handgrenade",     10.0f,  30.0f,  15.0f,  true  },
    {   6,    "plasmagun",       65.0f,  75.0f,  60.0f,  false },
    {   7,    "rocketlauncher",  20.0f,  85.0f,  70.0f,  true  },
    {   8,    "bfg",             15.0f,  90.0f,  80.0f,  true  },
};
static const int NUM_WEAPONS = sizeof( weaponTable ) / sizeof( weaponTable[0] );

// ============================================================================
// Weapon Statuses 
// ============================================================================

static const char* BotWeaponStatusName( int status ) {
    switch ( status ) {
        case WP_READY:       return "READY";
        case WP_OUTOFAMMO:   return "OUTOFAMMO";
        case WP_RELOAD:      return "RELOAD";
        case WP_HOLSTERED:   return "HOLSTERED";
        case WP_RISING:      return "RISING";
        case WP_LOWERING:    return "LOWERING";
        default:             return "UNKNOWN";
    }
}

// ============================================================================
// idBotPlayer
// ============================================================================

idBotPlayer::idBotPlayer() {
    clientNum = -1;
    active = false;
    player = NULL;
    currentYaw = 0.0f;
    targetYaw = 0.0f;
    turnRate = 180.0f;
    nextDirectionChange = 0;
    dirChangeInterval = 3000;

    aas = NULL;
    goalPosition = vec3_zero;
    goalAreaNum = 0;
    hasGoal = false;
    nextGoalTime = 0;
    lastPosition = vec3_zero;
    lastMoveCheckTime = 0;
    stuckCounter = 0;
    stuckRecoveryUntil = 0;
    stuckRecoveryDir = 0;

    navYaw = 0.0f;
    navMoveScale = 1.0f;
    navSideMove = 0;
    navJump = false;

    currentEnemy = NULL;
    enemyScanTime = 0;
    lastFireTime = 0;
    aimYaw = 0.0f;
    aimPitch = 0.0f;
    canSeeEnemy = false;
    enemyLostTime = 0;
    wantFire = false;
    ceasefireUntil = 0;
    wasFiringLastFrame = false;

    combatForwardMove = 0;
    combatSideMove = 0;
    strafeDir = 1;
    nextStrafeChange = 0;

    lastKnownHealth = 0;
    lastDamageTime = 0;
    damageTakenRecently = 0;
    takingFire = false;
    takingFireUntil = 0;

    reloadPending = false;
    reloadAttemptTime = 0;

    for ( int i = 0; i < MAX_TRACKED_ATTACKERS; i++ ) {
        recentAttackers[i].clientNum = -1;
        recentAttackers[i].lastHitTime = 0;
        recentAttackers[i].totalDamage = 0;
    }

    numKnownItems = 0;
    nextItemScanTime = 0;
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        knownItems[i].valid = false;
    }

    desiredWeapon = -1;
    nextWeaponCheckTime = 0;
}

idBotPlayer::~idBotPlayer() {
    Shutdown();
}

void idBotPlayer::Init( int botClientNum, const char* botName ) {
    clientNum = botClientNum;
    name = botName;
    active = true;
    player = NULL;

    currentYaw = gameLocal.random.RandomFloat() * 360.0f;
    targetYaw = currentYaw;
    turnRate = 180.0f + gameLocal.random.RandomFloat() * 90.0f;
    nextDirectionChange = 0;
    dirChangeInterval = 2000 + gameLocal.random.RandomInt( 3000 );

    navYaw = currentYaw;
    navMoveScale = 1.0f;
    navSideMove = 0;
    navJump = false;

    currentEnemy = NULL;
    enemyScanTime = 0;
    lastFireTime = 0;
    aimYaw = currentYaw;
    aimPitch = 0.0f;
    canSeeEnemy = false;
    enemyLostTime = 0;
    wantFire = false;
    ceasefireUntil = 0;
    wasFiringLastFrame = false;

    combatForwardMove = 0;
    combatSideMove = 0;
    strafeDir = 1;
    nextStrafeChange = 0;

    stuckRecoveryUntil = 0;
    stuckRecoveryDir = 0;

    lastKnownHealth = 0;
    lastDamageTime = 0;
    damageTakenRecently = 0;
    takingFire = false;
    takingFireUntil = 0;

    for ( int i = 0; i < MAX_TRACKED_ATTACKERS; i++ ) {
        recentAttackers[i].clientNum = -1;
        recentAttackers[i].lastHitTime = 0;
        recentAttackers[i].totalDamage = 0;
    }

    numKnownItems = 0;
    nextItemScanTime = 0;
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        knownItems[i].valid = false;
    }

    desiredWeapon = -1;
    nextWeaponCheckTime = 0;
    weaponTestState = BWTS_OFF;
    weaponTestStateTime = 0;
    weaponTestLogTime = 0;
    weaponTestStartClip = 0;
    weaponTestStartTotal = 0;
    reloadStartTime = 0;
    reloadWeaponSlot = -1;

    reloadPending = false;
    reloadAttemptTime = 0;
    reloadStartClip = 0;
    reloadStartTotal = 0;

    const char* guid = va( "bot_%d", botClientNum );
    gameLocal.ServerClientConnect( botClientNum, guid );

    idDict userInfo;
    userInfo.Set( "ui_name", botName );
    userInfo.Set( "ui_skin", "skins/characters/player/marine_mp_red" );
    userInfo.Set( "ui_team", "" );
    userInfo.Set( "ui_model", "model_mp_marine" );
    userInfo.Set( "ui_model_head", "model_mp_head_bald" );
    gameLocal.SetUserInfo( botClientNum, userInfo, false, false );

    gameLocal.ServerClientBegin( botClientNum );

    player = static_cast<idPlayer*>( gameLocal.entities[botClientNum] );

    if ( player ) {
        gameLocal.Printf( "Bot '%s' spawned as client %d\n", botName, botClientNum );
        lastKnownHealth = player->health;
        InitAAS();
    } else {
        gameLocal.Warning( "Failed to spawn bot '%s' as client %d\n", botName, botClientNum );
        active = false;
    }
}

// ============================================================================
//  THINK — Main Loop
//
//  Navigation and combat set intermediate state variables.
//  Think() builds the FINAL usercmd in ONE place. BUTTON_ATTACK is only
//  ever set here — nowhere else.
// ============================================================================
void idBotPlayer::Think() {
    if ( !active || !player ) {
        return;
    }

    if ( gameLocal.entities[ clientNum ] == NULL || gameLocal.entities[ clientNum ] != player ) {
        player = NULL;
        active = false;
        return;
    }

    gameLocal.mpGame.SetPlayerPing( clientNum, 0 );
    if ( !bot_showLag.GetBool() ) {
        player->isLagged = false;
    }

    if ( player->spectating ) {
        return;
    }

    // === Per-frame state reset ===
    wantFire = false;
    navYaw = currentYaw;
    navMoveScale = 1.0f;
    navSideMove = 0;
    navJump = false;
    combatForwardMove = 0;
    combatSideMove = 0;

    if ( bot_weaponTest.GetBool() ) {
        currentEnemy = NULL;
        canSeeEnemy = false;
        ceasefireUntil = 0;
        UpdateWeaponTest();
    } else {
        // === Awareness (always runs) ===
        UpdateDamageAwareness();
        ScanForItems();

        // === Navigation ===
        if ( aas ) {
            UpdateMovementAAS();
        } else {
            UpdateMovement();
        }

        // === Combat ===
        if ( bot_combat.GetBool() ) {
            UpdateCombat();
            if ( currentEnemy && canSeeEnemy ) {
                ComputeCombatMovement();
            }
        }

        // === Weapon selection ===
        UpdateWeaponSelection();
    }

    // === BUILD FINAL USERCMD ===
    {
        usercmd_t cmd;
        memset( &cmd, 0, sizeof( cmd ) );
        cmd.gameTime = gameLocal.time;
        cmd.gameFrame = gameLocal.framenum;

        // --- Smooth yaw turning ---
        float desiredYaw = navYaw;
        float deltaTime = MS2SEC( gameLocal.msec );
        float yawDiff = idMath::AngleNormalize180( desiredYaw - currentYaw );
        float maxTurn = turnRate * deltaTime;

        if ( idMath::Fabs( yawDiff ) <= maxTurn ) {
            currentYaw = desiredYaw;
        } else if ( yawDiff > 0 ) {
            currentYaw += maxTurn;
        } else {
            currentYaw -= maxTurn;
        }
        currentYaw = idMath::AngleNormalize360( currentYaw );

        // --- Movement ---
        bool inCombatMove = ( currentEnemy && canSeeEnemy && bot_combat.GetBool() );

        if ( inCombatMove ) {
            cmd.forwardmove = idMath::ClampChar( combatForwardMove );
            cmd.rightmove = idMath::ClampChar( combatSideMove );
        } else {
            cmd.forwardmove = (signed char)( 127.0f * idMath::ClampFloat( -1.0f, 1.0f, navMoveScale ) );
            cmd.rightmove = idMath::ClampChar( navSideMove );
        }

        if ( navJump ) {
            cmd.upmove = 127;
        }

        // --- View angles ---
        const idAngles& delta = player->GetDeltaViewAngles();

        if ( inCombatMove ) {
            cmd.angles[ 0 ] = ANGLE2SHORT( aimPitch - delta[ 0 ] );
            cmd.angles[ 1 ] = ANGLE2SHORT( aimYaw - delta[ 1 ] );
        } else {
            cmd.angles[ 0 ] = ANGLE2SHORT( 0.0f - delta[ 0 ] );
            cmd.angles[ 1 ] = ANGLE2SHORT( currentYaw - delta[ 1 ] );
        }
        cmd.angles[ 2 ] = ANGLE2SHORT( 0.0f - delta[ 2 ] );

        // --- FIRE / RELOAD CONTROL ---
        bool needsReload = false;
        bool issueReload = false;
        idWeapon* weapEnt = player->weapon.GetEntity();

        int clipAmmo = 0;
        int totalAmmo = 0;
        int weaponStatus = -1;

        if ( weapEnt ) {
            clipAmmo = weapEnt->AmmoInClip();
            totalAmmo = weapEnt->AmmoAvailable();
            weaponStatus = weapEnt->GetStatus();

            if ( bot_debugFire.GetBool() && gameLocal.framenum % 60 == 0 ) {
                gameLocal.Printf(
                    "Bot '%s': RELOAD CHECK — clip=%d, total=%d, wpn=%d pending=%d status=%s(%d)\n",
                    name.c_str(),
                    clipAmmo,
                    totalAmmo,
                    player->GetCurrentWeaponSlot(),
                    reloadPending ? 1 : 0,
                    BotWeaponStatusName( weaponStatus ),
                    weaponStatus
                );
            }

            if ( clipAmmo <= 0 && totalAmmo > 0 ) {
                needsReload = true;
            }

            if ( reloadPending ) {
                bool reloadCompleted = false;
                int reloadElapsed = gameLocal.time - reloadAttemptTime;

                if ( reloadStartClip <= 0 && clipAmmo > 0 ) {
                    reloadCompleted = true;
                }

                if ( clipAmmo > reloadStartClip || totalAmmo < reloadStartTotal ) {
                    reloadCompleted = true;
                }

                if ( reloadCompleted ) {
                    reloadPending = false;
                    reloadAttemptTime = 0;

                    if ( bot_debugFire.GetBool() || bot_weaponTest.GetBool() ) {
                        gameLocal.Printf(
                            "Bot '%s': reload complete slot=%d clip=%d total=%d status=%s(%d)\n",
                            name.c_str(),
                            player->GetCurrentWeaponSlot(),
                            clipAmmo,
                            totalAmmo,
                            BotWeaponStatusName( weaponStatus ),
                            weaponStatus
                        );
                    }
                } else {
                    int softTimeout = bot_weaponTest.GetBool() ? 3200 : 2500;
                    int hardTimeout = bot_weaponTest.GetBool() ? 5000 : 4000;
                    bool timedOut = false;

                    if ( bot_weaponTest.GetBool() ) {
                        if ( reloadElapsed > hardTimeout ) {
                            timedOut = true;
                        }
                    } else {
                        if ( weaponStatus != WP_RELOAD && weaponStatus != WP_RISING && reloadElapsed > softTimeout ) {
                            timedOut = true;
                        }
                        if ( reloadElapsed > hardTimeout ) {
                            timedOut = true;
                        }
                    }

                    if ( timedOut ) {
                        reloadPending = false;
                        reloadAttemptTime = 0;

                        if ( bot_debugFire.GetBool() || bot_weaponTest.GetBool() ) {
                            gameLocal.Printf(
                                "Bot '%s': reload timeout slot=%d clip=%d total=%d status=%s(%d) elapsed=%d\n",
                                name.c_str(),
                                player->GetCurrentWeaponSlot(),
                                clipAmmo,
                                totalAmmo,
                                BotWeaponStatusName( weaponStatus ),
                                weaponStatus,
                                reloadElapsed
                            );
                        }
                    }
                }
            }
        }

        if ( bot_weaponTest.GetBool() ) {
            if ( !reloadPending ) {
                if ( weaponTestState == BWTS_RELOAD_MG ) {
                    // Empty-mag reload: don't do it while weapon still reports READY.
                    if ( clipAmmo <= 0 && totalAmmo > 0 ) {
                        if ( weaponStatus != WP_READY ) {
                            issueReload = true;
                        }
                    } else {
                        // Defensive fallback if test state ever reaches here with ammo still in clip.
                        issueReload = true;
                    }
                }
            }
        } else {
            if ( needsReload && !reloadPending ) {
                // Empty-mag reload: wait until weapon leaves READY.
                if ( weaponStatus != WP_READY ) {
                    issueReload = true;
                }
            }
        }

        if ( issueReload ) {
            cmd.buttons &= ~BUTTON_ATTACK;
            wantFire = false;

            if ( weapEnt ) {
                weapEnt->EndAttack();
            }

            player->Reload();

            reloadPending = true;
            reloadAttemptTime = gameLocal.time;
            reloadStartClip = clipAmmo;
            reloadStartTotal = totalAmmo;

            if ( bot_debugFire.GetBool() || bot_weaponTest.GetBool() ) {
                gameLocal.Printf(
                    "Bot '%s': DIRECT reload call (slot=%d status=%s(%d) clip=%d total=%d)\n",
                    name.c_str(),
                    player->GetCurrentWeaponSlot(),
                    weapEnt ? BotWeaponStatusName( weapEnt->GetStatus() ) : "NONE",
                    weapEnt ? weapEnt->GetStatus() : -1,
                    clipAmmo,
                    totalAmmo
                );
            }

            if ( bot_weaponTest.GetBool() ) {
                if ( weaponTestState == BWTS_RELOAD_MG ) {
                    weaponTestState = BWTS_WAIT_RELOAD_MG;
                    weaponTestStateTime = gameLocal.time;
                }
            }
        } else if ( wantFire &&
                    !reloadPending &&
                    ( bot_weaponTest.GetBool() || ( currentEnemy && IsValidEnemy( currentEnemy ) ) ) ) {
            cmd.buttons |= BUTTON_ATTACK;
        } else {
            cmd.buttons &= ~BUTTON_ATTACK;
        }

        if ( bot_debugFire.GetBool() ) {
            bool fireNow = ( cmd.buttons & BUTTON_ATTACK ) != 0;

            if ( fireNow && !wasFiringLastFrame ) {
                gameLocal.Printf(
                    "Bot '%s': FIRE ON  (enemy=%s, LOS=%d, valid=%d, wpn=%d)\n",
                    name.c_str(),
                    currentEnemy ? currentEnemy->GetUserInfo()->GetString( "ui_name", "?" ) : "NONE",
                    canSeeEnemy ? 1 : 0,
                    currentEnemy ? ( IsValidEnemy( currentEnemy ) ? 1 : 0 ) : 0,
                    player->GetCurrentWeaponSlot()
                );
            }
            if ( !fireNow && wasFiringLastFrame ) {
                gameLocal.Printf(
                    "Bot '%s': FIRE OFF (enemy=%s, ceasefire=%d, reload=%d)\n",
                    name.c_str(),
                    currentEnemy ? currentEnemy->GetUserInfo()->GetString( "ui_name", "?" ) : "NONE",
                    ceasefireUntil > gameLocal.time ? 1 : 0,
                    reloadPending ? 1 : 0
                );
            }

            wasFiringLastFrame = fireNow;
        }

        if ( !bot_weaponTest.GetBool() ) {
            if ( desiredWeapon >= 0 && desiredWeapon != player->GetCurrentWeaponSlot() ) {
                if ( !needsReload && !reloadPending ) {
                    int oldSlot = player->GetCurrentWeaponSlot();

                    if ( weapEnt ) {
                        weapEnt->EndAttack();
                    }

                    player->SelectWeapon( desiredWeapon, false );

                    if ( bot_debugFire.GetBool() ) {
                        gameLocal.Printf(
                            "Bot '%s': DIRECT switch request=%d from cur=%d now=%d\n",
                            name.c_str(),
                            desiredWeapon,
                            oldSlot,
                            player->GetCurrentWeaponSlot()
                        );
                    }

                    desiredWeapon = -1;
                    nextWeaponCheckTime = gameLocal.time + 250;
                } else if ( bot_debugFire.GetBool() && gameLocal.framenum % 30 == 0 ) {
                    gameLocal.Printf(
                        "Bot '%s': switch blocked (needsReload=%d reloadPending=%d desired=%d cur=%d)\n",
                        name.c_str(),
                        needsReload ? 1 : 0,
                        reloadPending ? 1 : 0,
                        desiredWeapon,
                        player->GetCurrentWeaponSlot()
                    );
                }
            }
        }

        gameLocal.usercmds[ clientNum ] = cmd;
        player->usercmd = cmd;
    }

    if ( gameLocal.framenum % 60 == 0 ) {
        idVec3 pos = player->GetPhysics()->GetOrigin();

        int clipAmmo = 0;
        int totalAmmo = 0;
        idWeapon* weapEnt = player->weapon.GetEntity();
        if ( weapEnt ) {
            clipAmmo = weapEnt->AmmoInClip();
            totalAmmo = weapEnt->AmmoAvailable();
        }

        gameLocal.Printf(
            "Bot '%s': pos %.0f %.0f %.0f, goal %d, aas %s, enemy %s, wpn %d [%d/%d], items %d%s\n",
            name.c_str(),
            pos.x, pos.y, pos.z,
            hasGoal ? 1 : 0,
            aas ? "yes" : "no",
            currentEnemy ? currentEnemy->GetUserInfo()->GetString( "ui_name", "?" ) : "none",
            player->GetCurrentWeaponSlot(),
            clipAmmo, totalAmmo,
            numKnownItems,
            takingFire ? " [HIT]" : ""
        );
    }
}

// ============================================================================
// AAS Navigation
// ============================================================================

void idBotPlayer::InitAAS() {
    aas = NULL;
    aas = gameLocal.GetAAS( "aas48" );

    if ( !aas ) {
        for ( int i = 0; i < gameLocal.NumAAS(); i++ ) {
            idAAS* aasPtr = gameLocal.GetAAS( i );
            if ( aasPtr ) {
                aas = aasPtr;
                break;
            }
        }
    }

    if ( aas ) {
        gameLocal.Printf( "Bot '%s': AAS navigation initialized.\n", name.c_str() );
    } else {
        gameLocal.Printf( "Bot '%s': No AAS available. Using random wandering.\n", name.c_str() );
    }

    hasGoal = false;
    nextGoalTime = 0;
    lastPosition = vec3_zero;
    lastMoveCheckTime = 0;
    stuckCounter = 0;
}

void idBotPlayer::PickNewGoal() {
    if ( !aas || !player ) {
        hasGoal = false;
        return;
    }

    idVec3 currentPos = player->GetPhysics()->GetOrigin();
    idBounds searchBounds( idVec3( -128, -128, -128 ), idVec3( 128, 128, 128 ) );

    int currentArea = aas->PointReachableAreaNum( currentPos, searchBounds, AREA_REACHABLE_WALK );
    if ( currentArea == 0 ) {
        hasGoal = false;
        return;
    }

    struct goalCandidate_t {
        idVec3  pos;
        float   weight;
    };
    idList<goalCandidate_t> candidates;

    bool needHealth = ( player->health < 50 );
    bool needWeapons = ( player->GetCurrentWeaponSlot() <= 1 );

    // --- Known items weighted by need ---
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        if ( !knownItems[i].valid ) continue;
        if ( knownItems[i].lastVisitedTime > 0 &&
             gameLocal.time - knownItems[i].lastVisitedTime < 15000 ) {
            continue;
        }

        float weight = 1.0f;
        switch ( knownItems[i].category ) {
            case BOTITEM_HEALTH:  weight = needHealth ? 5.0f : 0.5f; break;
            case BOTITEM_ARMOR:   weight = needHealth ? 3.0f : 1.0f; break;
            case BOTITEM_WEAPON:  weight = needWeapons ? 4.0f : 1.5f; break;
            case BOTITEM_AMMO:    weight = 2.0f; break;
            default:              weight = 1.0f; break;
        }

        goalCandidate_t c;
        c.pos = knownItems[i].position;
        c.weight = weight;
        candidates.Append( c );
    }

    // --- Spawn points for exploration ---
    for ( int i = 0; i < gameLocal.num_entities; i++ ) {
        idEntity* ent = gameLocal.entities[i];
        if ( !ent ) continue;

        const char* classname = ent->spawnArgs.GetString( "classname", "" );
        if ( idStr::Icmp( classname, "info_player_deathmatch" ) == 0 ||
             idStr::Icmp( classname, "info_player_start" ) == 0 ) {
            idVec3 pos = ent->GetPhysics()->GetOrigin();
            int area = aas->PointReachableAreaNum( pos, searchBounds, AREA_REACHABLE_WALK );
            if ( area > 0 ) {
                goalCandidate_t c;
                c.pos = pos;
                c.weight = 0.5f;
                candidates.Append( c );
            }
        }
    }

    // --- Random exploration ---
    for ( int i = 0; i < 5; i++ ) {
        idVec3 randPoint = currentPos;
        randPoint.x += gameLocal.random.CRandomFloat() * 1024.0f;
        randPoint.y += gameLocal.random.CRandomFloat() * 1024.0f;
        int area = aas->PointReachableAreaNum( randPoint, searchBounds, AREA_REACHABLE_WALK );
        if ( area > 0 ) {
            goalCandidate_t c;
            c.pos = randPoint;
            c.weight = 0.3f;
            candidates.Append( c );
        }
    }

    if ( candidates.Num() == 0 ) {
        hasGoal = false;
        return;
    }

    int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP
                    | TFL_JUMP | TFL_AIR | TFL_TELEPORT | TFL_ELEVATOR;

    float totalWeight = 0.0f;
    for ( int i = 0; i < candidates.Num(); i++ ) {
        totalWeight += candidates[i].weight;
    }

    for ( int attempt = 0; attempt < 20; attempt++ ) {
        float roll = gameLocal.random.RandomFloat() * totalWeight;
        int idx = 0;
        float accum = 0.0f;
        for ( int i = 0; i < candidates.Num(); i++ ) {
            accum += candidates[i].weight;
            if ( accum >= roll ) {
                idx = i;
                break;
            }
        }

        idVec3 candidatePos = candidates[idx].pos;
        float distSq = ( candidatePos - currentPos ).LengthSqr();
        if ( distSq < 256.0f * 256.0f && attempt < 10 ) continue;

        int candidateArea = aas->PointReachableAreaNum( candidatePos, searchBounds, AREA_REACHABLE_WALK );
        if ( candidateArea == 0 ) continue;

        int travelTime = 0;
        idReachability *reach = NULL;
        if ( !aas->RouteToGoalArea( currentArea, currentPos, candidateArea, travelFlags, travelTime, &reach ) ) {
            continue;
        }

        goalPosition = candidatePos;
        goalAreaNum = candidateArea;
        hasGoal = true;
        return;
    }

    hasGoal = false;
}


bool idBotPlayer::CheckStuck() {
    if ( currentEnemy && canSeeEnemy ) {
        stuckCounter = 0;
        return false;
    }
    if ( gameLocal.time < stuckRecoveryUntil ) return false;
    if ( gameLocal.time - lastMoveCheckTime < 1000 ) return false;

    idVec3 currentPos = player->GetPhysics()->GetOrigin();
    float movedSq = ( currentPos - lastPosition ).LengthSqr();
    lastPosition = currentPos;
    lastMoveCheckTime = gameLocal.time;

    if ( movedSq < 32.0f * 32.0f ) {
        stuckCounter++;
        if ( stuckCounter >= 3 ) {
            stuckCounter = 0;
            return true;
        }
    } else {
        stuckCounter = 0;
    }
    return false;
}

void idBotPlayer::RecoverFromStuck() {
    stuckRecoveryDir = gameLocal.random.RandomInt( 4 );
    stuckRecoveryUntil = gameLocal.time + 600;
}


// ============================================================================
// Navigation — sets navYaw, navMoveScale, navSideMove, navJump
// ============================================================================

void idBotPlayer::UpdateMovementAAS() {
    idVec3 currentPos = player->GetPhysics()->GetOrigin();
    idBounds searchBounds( idVec3( -128, -128, -128 ), idVec3( 128, 128, 128 ) );
    int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP
                    | TFL_JUMP | TFL_AIR | TFL_TELEPORT | TFL_ELEVATOR;

    if ( gameLocal.time < stuckRecoveryUntil ) {
        switch ( stuckRecoveryDir ) {
            case 0:  navYaw = currentYaw + 180.0f; navMoveScale = 0.6f; break;
            case 1:  navYaw = currentYaw; navMoveScale = 0.3f; navSideMove = -100; break;
            case 2:  navYaw = currentYaw; navMoveScale = 0.3f; navSideMove = 100; break;
            case 3:  navYaw = currentYaw; navMoveScale = 1.0f; navJump = true; break;
        }
        return;
    }

    if ( CheckStuck() ) {
        RecoverFromStuck();
        hasGoal = false;
        nextGoalTime = gameLocal.time + 1000;
        return;
    }

    if ( !hasGoal && gameLocal.time >= nextGoalTime ) {
        PickNewGoal();
        if ( !hasGoal ) {
            nextGoalTime = gameLocal.time + 3000;
            return;
        }
        nextGoalTime = gameLocal.time + 500;
    }

    if ( !hasGoal ) return;

    idVec3 goalDelta = goalPosition - currentPos;
    goalDelta.z = 0.0f;
    if ( goalDelta.LengthSqr() < 64.0f * 64.0f ) {
        hasGoal = false;
        nextGoalTime = gameLocal.time + 500;
        int itemIdx = FindKnownItem( goalPosition );
        if ( itemIdx >= 0 ) {
            knownItems[itemIdx].lastVisitedTime = gameLocal.time;
        }
        return;
    }

    int currentArea = aas->PointReachableAreaNum( currentPos, searchBounds, AREA_REACHABLE_WALK );
    if ( currentArea == 0 ) {
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f; dir.Normalize();
        navYaw = dir.ToAngles().yaw;
        navMoveScale = 0.7f;
        return;
    }

    idVec3 org = currentPos;
    aas->PushPointIntoAreaNum( currentArea, org );
    if ( currentArea == 0 ) {
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f; dir.Normalize();
        navYaw = dir.ToAngles().yaw;
        navMoveScale = 0.7f;
        return;
    }

    idVec3 goal = goalPosition;
    int goalArea = goalAreaNum;
    aas->PushPointIntoAreaNum( goalArea, goal );
    if ( goalArea == 0 ) {
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f; dir.Normalize();
        navYaw = dir.ToAngles().yaw;
        navMoveScale = 0.7f;
        return;
    }

    aasPath_t path;

    if ( aas->WalkPathToGoal( path, currentArea, org, goalArea, goal, travelFlags ) ) {
        idVec3 moveDir = path.moveGoal - currentPos;
        moveDir.z = 0.0f;
        if ( moveDir.LengthSqr() < 1.0f ) return;

        moveDir.Normalize();
        float desiredYaw = moveDir.ToAngles().yaw;

        float yawDiff = idMath::Fabs( idMath::AngleNormalize180( desiredYaw - currentYaw ) );
        if ( yawDiff < 30.0f )       navMoveScale = 1.0f;
        else if ( yawDiff < 60.0f )  navMoveScale = 0.8f;
        else if ( yawDiff < 90.0f )  navMoveScale = 0.5f;
        else if ( yawDiff < 135.0f ) navMoveScale = 0.25f;
        else                         navMoveScale = 0.0f;

        navYaw = desiredYaw;

        if ( path.type == PATHTYPE_BARRIERJUMP || path.type == PATHTYPE_JUMP ) {
            navJump = true;
            navMoveScale = 1.0f;
        }

        float heightDiff = path.moveGoal.z - currentPos.z;
        if ( heightDiff > 24.0f && !navJump ) {
            idVec3 fwd;
            idAngles( 0.0f, desiredYaw, 0.0f ).ToVectors( &fwd, NULL, NULL );
            trace_t stepTrace;
            idVec3 stepStart = currentPos + idVec3( 0, 0, 16.0f );
            idVec3 stepEnd = stepStart + fwd * 48.0f;
            gameLocal.clip.TracePoint( stepTrace, stepStart, stepEnd, MASK_SOLID, player );
            if ( stepTrace.fraction < 1.0f ) navJump = true;
        }
    } else {
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f; dir.Normalize();
        navYaw = dir.ToAngles().yaw;
        navMoveScale = 0.5f;
    }
}


void idBotPlayer::UpdateMovement() {
    int currentTime = gameLocal.time;
    bool blocked = CheckBlocked();

    if ( blocked || currentTime >= nextDirectionChange ) {
        if ( blocked ) {
            targetYaw = currentYaw + 90.0f + gameLocal.random.RandomFloat() * 180.0f;
            nextDirectionChange = currentTime + 500;
        } else {
            targetYaw = currentYaw + ( gameLocal.random.RandomFloat() - 0.5f ) * 180.0f;
            nextDirectionChange = currentTime + dirChangeInterval;
            dirChangeInterval = 2000 + gameLocal.random.RandomInt( 3000 );
        }
    }
    navYaw = targetYaw;
    navMoveScale = 1.0f;
}

bool idBotPlayer::CheckBlocked() {
    if ( !player ) return false;

    idVec3 forward;
    idAngles angles( 0.0f, currentYaw, 0.0f );
    angles.ToVectors( &forward, NULL, NULL );

    idVec3 start = player->GetPhysics()->GetOrigin();
    start.z += 48.0f;
    idVec3 end = start + forward * 80.0f;

    trace_t trace;
    gameLocal.clip.TracePoint( trace, start, end, MASK_SOLID, player );
    return ( trace.fraction < 1.0f );
}


// ============================================================================
// Item Discovery
// ============================================================================

botItemCategory_t idBotPlayer::CategorizeItem( const char* classname ) {
    if ( !classname || !classname[0] ) return BOTITEM_NONE;

    if ( idStr::FindText( classname, "weapon_" ) == 0 ) return BOTITEM_WEAPON;
    if ( idStr::FindText( classname, "ammo_" ) == 0 ) return BOTITEM_AMMO;
    if ( idStr::FindText( classname, "item_health" ) == 0 ||
         idStr::FindText( classname, "item_medkit" ) == 0 ) return BOTITEM_HEALTH;
    if ( idStr::FindText( classname, "item_armor" ) == 0 ) return BOTITEM_ARMOR;
    if ( idStr::FindText( classname, "item_powerup" ) == 0 ||
         idStr::FindText( classname, "powerup_" ) == 0 ) return BOTITEM_POWERUP;

    return BOTITEM_NONE;
}

int idBotPlayer::FindKnownItem( const idVec3& pos ) {
    float bestDistSq = 128.0f * 128.0f;
    int bestIdx = -1;
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        if ( !knownItems[i].valid ) continue;
        float distSq = ( knownItems[i].position - pos ).LengthSqr();
        if ( distSq < bestDistSq ) {
            bestDistSq = distSq;
            bestIdx = i;
        }
    }
    return bestIdx;
}

int idBotPlayer::RememberItem( idEntity* ent ) {
    if ( !ent ) return -1;

    idVec3 pos = ent->GetPhysics()->GetOrigin();
    int existing = FindKnownItem( pos );
    if ( existing >= 0 ) {
        knownItems[existing].lastSeenTime = gameLocal.time;
        knownItems[existing].wasAvailable = true;
        return existing;
    }

    int slot = -1;
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        if ( !knownItems[i].valid ) { slot = i; break; }
    }

    if ( slot < 0 ) {
        int oldestTime = gameLocal.time;
        slot = 0;
        for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
            if ( knownItems[i].lastSeenTime < oldestTime ) {
                oldestTime = knownItems[i].lastSeenTime;
                slot = i;
            }
        }
    }

    const char* classname = ent->spawnArgs.GetString( "classname", "" );
    knownItems[slot].valid = true;
    knownItems[slot].position = pos;
    knownItems[slot].classname = classname;
    knownItems[slot].category = CategorizeItem( classname );
    knownItems[slot].lastSeenTime = gameLocal.time;
    knownItems[slot].lastVisitedTime = 0;
    knownItems[slot].wasAvailable = true;

    if ( aas ) {
        idBounds searchBounds( idVec3( -128, -128, -128 ), idVec3( 128, 128, 128 ) );
        knownItems[slot].areaNum = aas->PointReachableAreaNum( pos, searchBounds, AREA_REACHABLE_WALK );
    } else {
        knownItems[slot].areaNum = 0;
    }

    numKnownItems = 0;
    for ( int i = 0; i < MAX_KNOWN_ITEMS; i++ ) {
        if ( knownItems[i].valid ) numKnownItems++;
    }
    return slot;
}

void idBotPlayer::ScanForItems() {
    if ( !player || gameLocal.time < nextItemScanTime ) return;
    nextItemScanTime = gameLocal.time + 500;

    idVec3 myPos = player->GetEyePosition();
    idVec3 myForward = player->viewAngles.ToForward();
    float scanRadius = 768.0f;
    float fovCos = idMath::Cos( DEG2RAD( 100.0f ) );

    for ( int i = 0; i < gameLocal.num_entities; i++ ) {
        idEntity* ent = gameLocal.entities[i];
        if ( !ent || !ent->IsType( idItem::Type ) ) continue;

        idVec3 itemPos = ent->GetPhysics()->GetOrigin();
        idVec3 toItem = itemPos - myPos;
        float dist = toItem.Length();
        if ( dist > scanRadius || dist < 1.0f ) continue;

        idVec3 dirNorm = toItem;
        dirNorm.Normalize();
        float dot = myForward * dirNorm;
        if ( dist > 200.0f && dot < fovCos ) continue;

        trace_t tr;
        gameLocal.clip.TracePoint( tr, myPos, itemPos, MASK_SOLID, player );
        if ( tr.fraction < 0.9f ) continue;

        RememberItem( ent );
    }
}


// ============================================================================
// Weapon Management
// ============================================================================

void idBotPlayer::DebugPrintWeaponSlots() {
    if ( !player ) {
        return;
    }

    int curSlot = player->GetCurrentWeaponSlot();

    gameLocal.Printf(
        "Bot '%s': === WEAPON SLOT DUMP === currentSlot=%d weaponsBits=0x%08x\n",
        name.c_str(),
        curSlot,
        player->inventory.weapons
    );

    for ( int slot = 0; slot < 16; slot++ ) {
        bool owned = ( player->inventory.weapons & ( 1 << slot ) ) != 0;
        if ( owned ) {
            gameLocal.Printf(
                "Bot '%s': owns slot %d  clip=%d\n",
                name.c_str(),
                slot,
                player->inventory.clip[slot]
            );
        }
    }
}

void idBotPlayer::SetupWeaponTestLoadout() {
    if ( !player ) {
        return;
    }

    // Confirmed by runtime test in this build:
    const int PISTOL_SLOT = 3;
    const int MG_SLOT = 6;

    // Give weapons
    player->Give( "weapon", "weapon_pistol" );
    player->Give( "weapon", "weapon_machinegun" );

    // Give shared reserve ammo
    player->Give( "ammo_clip", "80" );

    // Seed clips directly for deterministic testing
    player->inventory.clip[ PISTOL_SLOT ] = 12;
    player->inventory.clip[ MG_SLOT ] = 5;

    gameLocal.Printf(
        "Bot '%s': TEST LOADOUT seeded pistol slot=%d clip=%d, mg slot=%d clip=%d\n",
        name.c_str(),
        PISTOL_SLOT,
        player->inventory.clip[ PISTOL_SLOT ],
        MG_SLOT,
        player->inventory.clip[ MG_SLOT ]
    );

    DebugPrintWeaponSlots();
}

bool idBotPlayer::HasWeapon( int slot ) {
    if ( !player || slot < 0 || slot >= NUM_WEAPONS ) return false;
    return ( player->inventory.weapons & ( 1 << slot ) ) != 0;
}

bool idBotPlayer::CurrentWeaponReloadable() {
    if ( !player ) {
        return false;
    }

    idWeapon* weapEnt = player->weapon.GetEntity();
    if ( !weapEnt ) {
        return false;
    }

    int clipAmmo = weapEnt->AmmoInClip();
    int totalAmmo = weapEnt->AmmoAvailable();

    return ( clipAmmo <= 0 && totalAmmo > 0 );
}

bool idBotPlayer::CurrentWeaponDry() {
    if ( !player ) {
        return false;
    }

    idWeapon* weapEnt = player->weapon.GetEntity();
    if ( !weapEnt ) {
        return false;
    }

    int clipAmmo = weapEnt->AmmoInClip();
    int totalAmmo = weapEnt->AmmoAvailable();

    return ( clipAmmo <= 0 && totalAmmo <= 0 );
}

int idBotPlayer::PickFallbackWeapon() {
    // Conservative MP-safe order for now
    const int fallbackOrder[] = { 3, 2, 6, 4, 7, 1, 0 };
    const int count = sizeof( fallbackOrder ) / sizeof( fallbackOrder[0] );

    for ( int i = 0; i < count; i++ ) {
        int slot = fallbackOrder[i];
        if ( slot == player->GetCurrentWeaponSlot() ) {
            continue;
        }
        if ( HasWeapon( slot ) ) {
            return slot;
        }
    }

    return 0;
}

void idBotPlayer::UpdateWeaponTest() {
    if ( !player ) {
        return;
    }

    const int PISTOL_SLOT = 3;
    const int MG_SLOT = 6;

    if ( player->health <= 0 || player->spectating ) {
        wantFire = false;
        ceasefireUntil = 0;
        reloadPending = false;
        reloadAttemptTime = 0;
        reloadStartClip = 0;
        reloadStartTotal = 0;
        weaponTestState = BWTS_OFF;
        weaponTestStateTime = gameLocal.time + 1000;
        return;
    }

    idWeapon* weapEnt = player->weapon.GetEntity();
    int curSlot = player->GetCurrentWeaponSlot();
    int clipAmmo = weapEnt ? weapEnt->AmmoInClip() : 0;
    int totalAmmo = weapEnt ? weapEnt->AmmoAvailable() : 0;
    int weaponStatus = weapEnt ? weapEnt->GetStatus() : -1;


    switch ( weaponTestState ) {
        case BWTS_OFF:
            wantFire = false;
            ceasefireUntil = 0;
            desiredWeapon = -1;
            reloadPending = false;
            reloadAttemptTime = 0;
            reloadStartClip = 0;
            reloadStartTotal = 0;
            weaponTestState = BWTS_SETUP_SWITCH_TEST;
            weaponTestStateTime = gameLocal.time;
            break;

        case BWTS_SETUP_SWITCH_TEST:
            if ( gameLocal.time < weaponTestStateTime ) {
                wantFire = false;
                break;
            }

            wantFire = false;
            ceasefireUntil = 0;
            SetupWeaponTestLoadout();
            weaponTestState = BWTS_SWITCH_TO_PISTOL;
            weaponTestStateTime = gameLocal.time + 100;
            break;

        case BWTS_SWITCH_TO_PISTOL:
            if ( gameLocal.time < weaponTestStateTime ) {
                wantFire = false;
                break;
            }

            wantFire = false;
            ceasefireUntil = 0;

            weaponTestStartClip = clipAmmo;
            weaponTestStartTotal = totalAmmo;

            if ( curSlot != PISTOL_SLOT ) {
                if ( weapEnt ) {
                    weapEnt->EndAttack();
                }
                player->SelectWeapon( PISTOL_SLOT, false );
            }

            weaponTestState = BWTS_WAIT_FOR_PISTOL;
            weaponTestStateTime = gameLocal.time;
            break;

        case BWTS_WAIT_FOR_PISTOL:
            wantFire = false;
            ceasefireUntil = 0;

            if ( curSlot == PISTOL_SLOT ) {
                gameLocal.Printf(
                    "Bot '%s': TEST pistol confirmed slot=%d clip=%d total=%d\n",
                    name.c_str(), curSlot, clipAmmo, totalAmmo
                );
                DebugPrintWeaponSlots();
                weaponTestState = BWTS_SWITCH_TO_MG;
                weaponTestStateTime = gameLocal.time + 300;
            } else {
                const int quietBeforeRetryMs = 350;
                const int totalTimeoutMs = 3500;

                int weaponStatus = weapEnt ? weapEnt->GetStatus() : -1;
                bool weaponBusy =
                    ( weaponStatus == WP_RISING ||
                      weaponStatus == WP_LOWERING ||
                      weaponStatus == WP_HOLSTERED );

                bool valuesChanged =
                    ( clipAmmo != weaponTestStartClip ) ||
                    ( totalAmmo != weaponTestStartTotal );

                if ( valuesChanged ) {
                    weaponTestStartClip = clipAmmo;
                    weaponTestStartTotal = totalAmmo;
                    weaponTestStateTime = gameLocal.time;

                    gameLocal.Printf(
                        "Bot '%s': TEST pistol wait sees weapon activity cur=%d clip=%d total=%d, delaying retry\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                } else if ( weaponBusy ) {
                    // Weapon is visibly still transitioning; do not retry yet.
                    if ( gameLocal.time - weaponTestStateTime > totalTimeoutMs ) {
                        gameLocal.Printf(
                            "Bot '%s': TEST pistol switch hard timeout while busy cur=%d expected=%d status=%s(%d), forcing retry\n",
                            name.c_str(),
                            curSlot,
                            PISTOL_SLOT,
                            BotWeaponStatusName( weaponStatus ),
                            weaponStatus
                        );
                        DebugPrintWeaponSlots();
                        weaponTestState = BWTS_SWITCH_TO_PISTOL;
                        weaponTestStateTime = gameLocal.time + 250;
                    }
                } else if ( gameLocal.time - weaponTestStateTime > totalTimeoutMs ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST pistol switch hard timeout cur=%d expected=%d forcing retry\n",
                        name.c_str(), curSlot, PISTOL_SLOT
                    );
                    DebugPrintWeaponSlots();
                    weaponTestState = BWTS_SWITCH_TO_PISTOL;
                    weaponTestStateTime = gameLocal.time + 250;
                } else if ( gameLocal.time - weaponTestStateTime >= quietBeforeRetryMs ) {
                    DebugPrintWeaponSlots();
                    weaponTestState = BWTS_SWITCH_TO_PISTOL;
                    weaponTestStateTime = gameLocal.time + 250;
                }
            }
            break;

        case BWTS_SWITCH_TO_MG:
            if ( gameLocal.time < weaponTestStateTime ) {
                wantFire = false;
                break;
            }

            wantFire = false;
            ceasefireUntil = 0;

            weaponTestStartClip = clipAmmo;
            weaponTestStartTotal = totalAmmo;

            if ( curSlot != MG_SLOT ) {
                if ( weapEnt ) {
                    weapEnt->EndAttack();
                }
                player->SelectWeapon( MG_SLOT, false );
            } 

            weaponTestState = BWTS_WAIT_FOR_MG;
            weaponTestStateTime = gameLocal.time;
            break;

        case BWTS_WAIT_FOR_MG:
            wantFire = false;
            ceasefireUntil = 0;

            if ( curSlot == MG_SLOT ) {
                if ( clipAmmo > 0 ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST MG confirmed slot=%d clip=%d total=%d\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                    DebugPrintWeaponSlots();
                    weaponTestStartClip = clipAmmo;
                    weaponTestStartTotal = totalAmmo;
                    weaponTestState = BWTS_FIRE_MG;
                    weaponTestStateTime = gameLocal.time + 250;
                } else if ( totalAmmo > 0 ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST MG confirmed but empty, reload next slot=%d clip=%d total=%d\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                    weaponTestState = BWTS_RELOAD_MG;
                    weaponTestStateTime = gameLocal.time;
                } else {
                    gameLocal.Printf(
                        "Bot '%s': TEST MG confirmed but fully dry slot=%d clip=%d total=%d, falling back to pistol\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                    weaponTestState = BWTS_SWITCH_TO_PISTOL_AFTER_DRY;
                    weaponTestStateTime = gameLocal.time + 250;
                }
            } else {
                const int quietBeforeRetryMs = 350;
                const int totalTimeoutMs = 3500;

                int weaponStatus = weapEnt ? weapEnt->GetStatus() : -1;
                bool weaponBusy =
                    ( weaponStatus == WP_RISING ||
                      weaponStatus == WP_LOWERING ||
                      weaponStatus == WP_HOLSTERED );

                bool valuesChanged =
                    ( clipAmmo != weaponTestStartClip ) ||
                    ( totalAmmo != weaponTestStartTotal );

                if ( valuesChanged ) {
                    weaponTestStartClip = clipAmmo;
                    weaponTestStartTotal = totalAmmo;
                    weaponTestStateTime = gameLocal.time;

                    gameLocal.Printf(
                        "Bot '%s': TEST MG wait sees weapon activity cur=%d clip=%d total=%d, delaying retry\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                } else if ( weaponBusy ) {
                    // Weapon is visibly still transitioning; do not retry yet.
                    if ( gameLocal.time - weaponTestStateTime > totalTimeoutMs ) {
                        gameLocal.Printf(
                            "Bot '%s': TEST MG switch hard timeout while busy cur=%d expected=%d status=%s(%d), forcing retry\n",
                            name.c_str(),
                            curSlot,
                            MG_SLOT,
                            BotWeaponStatusName( weaponStatus ),
                            weaponStatus
                        );
                        DebugPrintWeaponSlots();
                        weaponTestState = BWTS_SWITCH_TO_MG;
                        weaponTestStateTime = gameLocal.time + 250;
                    }
                } else if ( gameLocal.time - weaponTestStateTime > totalTimeoutMs ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST MG switch hard timeout cur=%d expected=%d forcing retry\n",
                        name.c_str(), curSlot, MG_SLOT
                    );
                    DebugPrintWeaponSlots();
                    weaponTestState = BWTS_SWITCH_TO_MG;
                    weaponTestStateTime = gameLocal.time + 250;
                } else if ( gameLocal.time - weaponTestStateTime >= quietBeforeRetryMs ) {
                    DebugPrintWeaponSlots();
                    weaponTestState = BWTS_SWITCH_TO_MG;
                    weaponTestStateTime = gameLocal.time + 250;
                }
            }
            break;

        case BWTS_FIRE_MG:
            if ( gameLocal.time < weaponTestStateTime ) {
                wantFire = false;
                break;
            }

            wantFire = true;

            if ( curSlot != MG_SLOT ) {
                wantFire = false;
                gameLocal.Printf(
                    "Bot '%s': TEST fire interrupted, weapon changed cur=%d expected=%d\n",
                    name.c_str(), curSlot, MG_SLOT
                );
                weaponTestState = BWTS_WAIT_AFTER_FIRE;
                weaponTestStateTime = gameLocal.time;
                break;
            }

            if ( gameLocal.time - weaponTestStateTime > 1200 ) {
                wantFire = false;
                gameLocal.Printf(
                    "Bot '%s': TEST fire window done slot=%d clip=%d total=%d\n",
                    name.c_str(), curSlot, clipAmmo, totalAmmo
                );
                weaponTestState = BWTS_WAIT_AFTER_FIRE;
                weaponTestStateTime = gameLocal.time;
            }
            break;

        case BWTS_WAIT_AFTER_FIRE:
            wantFire = false;
            ceasefireUntil = 0;

            if ( curSlot == MG_SLOT ) {
                if ( clipAmmo <= 0 ) {
                    if ( totalAmmo > 0 ) {
                        gameLocal.Printf(
                            "Bot '%s': TEST MG empty, requesting reload slot=%d clip=%d total=%d\n",
                            name.c_str(), curSlot, clipAmmo, totalAmmo
                        );
                        weaponTestState = BWTS_RELOAD_MG;
                        weaponTestStateTime = gameLocal.time;
                    } else {
                        gameLocal.Printf(
                            "Bot '%s': TEST MG dry, no reserve ammo slot=%d clip=%d total=%d, falling back to pistol\n",
                            name.c_str(), curSlot, clipAmmo, totalAmmo
                        );
                        weaponTestState = BWTS_SWITCH_TO_PISTOL_AFTER_DRY;
                        weaponTestStateTime = gameLocal.time + 250;
                    }
                } else if ( gameLocal.time - weaponTestStateTime > 750 ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST MG still has ammo after fire window slot=%d clip=%d total=%d, firing again\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo
                    );
                    weaponTestState = BWTS_FIRE_MG;
                    weaponTestStateTime = gameLocal.time;
                }
            } else {
                // Weapon changed away from MG after the burst.
                // If MG is now dry with no reserve, fall straight back to pistol flow.
                if ( HasWeapon( MG_SLOT ) ) {
                    int mgClip = player->inventory.clip[ MG_SLOT ];
                    int mgAmmo = player->inventory.ammo[ MG_SLOT ];

                    if ( mgClip <= 0 && mgAmmo <= 0 ) {
                        gameLocal.Printf(
                            "Bot '%s': TEST weapon changed after fire and MG is fully dry, falling back to pistol\n",
                            name.c_str()
                        );
                        weaponTestState = BWTS_SWITCH_TO_PISTOL_AFTER_DRY;
                        weaponTestStateTime = gameLocal.time + 250;
                    } else {
                        gameLocal.Printf(
                            "Bot '%s': TEST weapon changed unexpectedly after fire, cur=%d expected=%d\n",
                            name.c_str(), curSlot, MG_SLOT
                        );
                        weaponTestState = BWTS_SWITCH_TO_MG;
                        weaponTestStateTime = gameLocal.time + 250;
                    }
                } else {
                    gameLocal.Printf(
                        "Bot '%s': TEST weapon changed unexpectedly after fire, cur=%d expected=%d\n",
                        name.c_str(), curSlot, MG_SLOT
                    );
                    weaponTestState = BWTS_SWITCH_TO_MG;
                    weaponTestStateTime = gameLocal.time + 250;
                }
            }
            break;

        case BWTS_RELOAD_MG:
            wantFire = false;
            ceasefireUntil = 0;

            if ( gameLocal.time < weaponTestStateTime ) {
                break;
            }

            // Think() performs the actual reload when it sees this state.
            break;

        case BWTS_WAIT_RELOAD_MG:
            wantFire = false;
            ceasefireUntil = 0;

            if ( clipAmmo > 0 ) {
                gameLocal.Printf(
                    "Bot '%s': TEST reload success slot=%d clip=%d total=%d\n",
                    name.c_str(), curSlot, clipAmmo, totalAmmo
                );

                weaponTestStartClip = clipAmmo;
                weaponTestStartTotal = totalAmmo;

                weaponTestState = BWTS_POST_RELOAD_SETTLE;
                weaponTestStateTime = gameLocal.time;
                reloadAttemptTime = gameLocal.time;
            } else if ( !reloadPending && ( gameLocal.time - weaponTestStateTime ) > 4500 ) {
                gameLocal.Printf(
                    "Bot '%s': TEST reload failed slot=%d clip=%d total=%d\n",
                    name.c_str(), curSlot, clipAmmo, totalAmmo
                );

                if ( totalAmmo > 0 ) {
                    weaponTestState = BWTS_RELOAD_MG;
                    weaponTestStateTime = gameLocal.time + 250;
                } else {
                    weaponTestState = BWTS_SWITCH_TO_PISTOL_AFTER_DRY;
                    weaponTestStateTime = gameLocal.time + 250;
                }
            }
            break;

        case BWTS_POST_RELOAD_SETTLE:
            wantFire = false;
            ceasefireUntil = 0;

            if ( weapEnt ) {
                const int quietPeriodMs = 350;
                const int maxSettleMs = 2500;

                bool weaponStillBusy =
                    ( weaponStatus == WP_RELOAD ||
                      weaponStatus == WP_RISING ||
                      weaponStatus == WP_LOWERING ||
                      weaponStatus == WP_HOLSTERED );

                bool valuesChanged =
                    ( clipAmmo != weaponTestStartClip ) ||
                    ( totalAmmo != weaponTestStartTotal );

                if ( weaponStillBusy || valuesChanged ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST post-reload activity observed, restarting quiet timer slot=%d clip=%d total=%d status=%s(%d)\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo,
                        BotWeaponStatusName( weaponStatus ), weaponStatus
                    );

                    weaponTestStartClip = clipAmmo;
                    weaponTestStartTotal = totalAmmo;
                    reloadAttemptTime = gameLocal.time;
                } else if ( gameLocal.time - reloadAttemptTime >= quietPeriodMs ) {
                    weaponTestState = BWTS_SWITCH_TO_PISTOL;
                    weaponTestStateTime = gameLocal.time;
                } else if ( gameLocal.time - weaponTestStateTime >= maxSettleMs ) {
                    gameLocal.Printf(
                        "Bot '%s': TEST post-reload settle max wait reached slot=%d clip=%d total=%d status=%s(%d), forcing pistol switch\n",
                        name.c_str(), curSlot, clipAmmo, totalAmmo,
                        BotWeaponStatusName( weaponStatus ), weaponStatus
                    );
                    weaponTestState = BWTS_SWITCH_TO_PISTOL;
                    weaponTestStateTime = gameLocal.time;
                }
            } else {
                weaponTestState = BWTS_SWITCH_TO_PISTOL;
                weaponTestStateTime = gameLocal.time;
            }
            break;

        case BWTS_SWITCH_TO_PISTOL_AFTER_DRY:
            if ( gameLocal.time < weaponTestStateTime ) {
                wantFire = false;
                break;
            }

            wantFire = false;
            ceasefireUntil = 0;

            if ( curSlot != PISTOL_SLOT ) {
                if ( weapEnt ) {
                    weapEnt->EndAttack();
                }
                player->SelectWeapon( PISTOL_SLOT, false );
            }

            weaponTestState = BWTS_WAIT_FOR_PISTOL_AFTER_DRY;
            weaponTestStateTime = gameLocal.time;
            break;

        case BWTS_WAIT_FOR_PISTOL_AFTER_DRY:
            wantFire = false;
            ceasefireUntil = 0;

            if ( curSlot == PISTOL_SLOT ) {
                gameLocal.Printf(
                    "Bot '%s': TEST dry fallback pistol confirmed slot=%d clip=%d total=%d; restarting test\n",
                    name.c_str(), curSlot, clipAmmo, totalAmmo
                );
                DebugPrintWeaponSlots();
                weaponTestState = BWTS_OFF;
                weaponTestStateTime = gameLocal.time + 1000;
            } else if ( gameLocal.time - weaponTestStateTime > 2000 ) {
                gameLocal.Printf(
                    "Bot '%s': TEST dry fallback pistol timeout cur=%d expected=%d retrying\n",
                    name.c_str(), curSlot, PISTOL_SLOT
                );
                weaponTestState = BWTS_SWITCH_TO_PISTOL_AFTER_DRY;
                weaponTestStateTime = gameLocal.time + 250;
            }
            break;

        case BWTS_SWITCH_TO_PLASMA:
        case BWTS_WAIT_FOR_PLASMA:
        case BWTS_FIRE_PLASMA:
        case BWTS_WAIT_AFTER_FIRE2:
        case BWTS_RELOAD_PLASMA:
        case BWTS_WAIT_RELOAD_PLASMA:
            wantFire = false;
            ceasefireUntil = 0;
            weaponTestState = BWTS_OFF;
            weaponTestStateTime = gameLocal.time + 1000;
            break;

        default:
            wantFire = false;
            ceasefireUntil = 0;
            weaponTestState = BWTS_OFF;
            weaponTestStateTime = gameLocal.time + 500;
            break;
    }
}

float idBotPlayer::RateWeapon( int slot, float distToEnemy ) {
    // Don't rate weapons we've never actually picked up ammo for
    // Slot 8 (BFG) is especially problematic — it might show as owned but empty
//    if ( slot >= 5 && !HasWeapon( slot ) ) {
//        return 0.0f;
//    }
    // Only rate weapons 0-7, slot 8 (BFG) is not available in standard MP
    if ( slot > 7 ) {
        return 0.0f;
    }
    if ( slot < 0 || slot >= NUM_WEAPONS ) return 0.0f;
    if ( !HasWeapon( slot ) ) return 0.0f;

    // If this is the current weapon and it is reloadable, keep it highly preferred.
    // We want reload to beat tactical switching.
    if ( slot == player->GetCurrentWeaponSlot() && CurrentWeaponReloadable() ) {
        return 1000.0f;
    }

    if ( slot == 0 ) return 1.0f;

    // Check ammo
    //     // TODO: Add proper ammo checking once we know the d3xp ammo type decl names
    // For now, rate purely on weapon ownership
    /*
    if ( slot > 1 ) {
        const char* ammoNames[] = {
            "",              // 0: fists
            "",              // 1: pistol (infinite)
            "ammo_shells",   // 2: shotgun
            "ammo_clip",     // 3: machinegun
            "ammo_belt",     // 4: chaingun
            "ammo_grenades", // 5: grenades
            "ammo_cells",    // 6: plasma
            "ammo_rockets",  // 7: rockets
            "ammo_bfg",      // 8: bfg
        };

        if ( slot < 9 && ammoNames[slot][0] != '\0' ) {
            int ammoAvail = player->inventory.HasAmmo( ammoNames[slot], 1 );
            if ( ammoAvail <= 0 ) {
                return 0.0f;
            }
        }
    }
*/
    // Check ammo for the currently held weapon using the weapon entity
    // (We can only query ammo details for the active weapon)
    if ( slot == player->GetCurrentWeaponSlot() && slot > 1 ) {
        idWeapon* weapEnt = player->weapon.GetEntity();
        if ( weapEnt ) {
            int clipAmmo = weapEnt->AmmoInClip();
            int totalAmmo = weapEnt->AmmoAvailable();
            // totalAmmo == -1 means infinite
            if ( clipAmmo <= 0 && totalAmmo == 0 ) {
                return 0.0f;  // Completely empty
            }
        }
    }

    const botWeaponInfo_t& info = weaponTable[slot];
    float rating;

    if ( distToEnemy < 200.0f ) {
        rating = info.ratingClose;
        if ( info.dangerous && distToEnemy < 150.0f ) {
            rating *= 0.2f;
        }
    } else if ( distToEnemy < 600.0f ) {
        rating = info.ratingMid;
    } else {
        rating = info.ratingFar;
    }

    return rating;
}

void idBotPlayer::UpdateWeaponSelection() {
    if ( !player || gameLocal.time < nextWeaponCheckTime ) {
        return;
    }

    nextWeaponCheckTime = gameLocal.time + 500;

    idWeapon* weapEnt = player->weapon.GetEntity();
    int curSlot = player->GetCurrentWeaponSlot();

    int clipAmmo = 0;
    int totalAmmo = 0;
    int weaponStatus = -1;

    if ( weapEnt ) {
        clipAmmo = weapEnt->AmmoInClip();
        totalAmmo = weapEnt->AmmoAvailable();
        weaponStatus = weapEnt->GetStatus();
    }

    float distToEnemy = 500.0f;
    if ( currentEnemy && canSeeEnemy ) {
        idVec3 toEnemy = currentEnemy->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin();
        distToEnemy = toEnemy.Length();
    }

    bool dry = CurrentWeaponDry();
    bool emptyButReloadable = ( clipAmmo <= 0 && totalAmmo > 0 );
    bool weaponBusy =
        ( weaponStatus == WP_RELOAD ||
          weaponStatus == WP_RISING ||
          weaponStatus == WP_LOWERING ||
          weaponStatus == WP_HOLSTERED );

    if ( bot_debugFire.GetBool() && gameLocal.framenum % 60 == 0 ) {
        gameLocal.Printf(
            "Bot '%s': WEAPON STATE cur=%d clip=%d total=%d dry=%d reloadPending=%d busy=%d desired=%d\n",
            name.c_str(),
            curSlot,
            clipAmmo,
            totalAmmo,
            dry ? 1 : 0,
            reloadPending ? 1 : 0,
            weaponBusy ? 1 : 0,
            desiredWeapon
        );
    }

    // Never request switches while a reload is already in progress.
    if ( reloadPending ) {
        desiredWeapon = -1;
        return;
    }

    // If the weapon is empty but has reserve ammo, let Think() drive reload.
    if ( emptyButReloadable ) {
        desiredWeapon = -1;
        return;
    }

    // Avoid tactical switch churn while the weapon is visibly busy changing state.
    if ( weaponBusy ) {
        desiredWeapon = -1;
        return;
    }

    // If the current weapon is completely dry, switch away immediately.
    if ( dry ) {
        if ( bot_debugFire.GetBool() ) {
            gameLocal.Printf(
                "Bot '%s': dry weapon on slot %d, calling NextBestWeapon()\n",
                name.c_str(), curSlot
            );
        }

        player->NextBestWeapon();
        nextWeaponCheckTime = gameLocal.time + 750;
        desiredWeapon = -1;
        return;
    }

    // Normal tactical rating.
    float bestRating = -1.0f;
    int bestSlot = -1;

    for ( int i = 0; i < NUM_WEAPONS; i++ ) {
        int slot = weaponTable[i].slot;
        float rating = RateWeapon( slot, distToEnemy );

        if ( slot == 0 && bestSlot > 0 ) {
            continue;
        }

        if ( rating > bestRating ) {
            bestRating = rating;
            bestSlot = slot;
        }
    }

    if ( bestSlot >= 0 && bestSlot != curSlot ) {
        float curRating = RateWeapon( curSlot, distToEnemy );

        // Require a meaningful upgrade before switching tactically.
        if ( curRating > 0.0f && bestRating < curRating * 1.2f ) {
            desiredWeapon = -1;
            return;
        }

        if ( desiredWeapon != bestSlot ) {
            desiredWeapon = bestSlot;

            if ( bot_debugFire.GetBool() ) {
                gameLocal.Printf(
                    "Bot '%s': tactical switch %d -> %d (cur=%.1f best=%.1f)\n",
                    name.c_str(), curSlot, bestSlot, curRating, bestRating
                );
            }
        }
    } else {
        desiredWeapon = -1;
    }
}

// ============================================================================
// Damage Awareness
// ============================================================================

void idBotPlayer::UpdateDamageAwareness() {
    if ( !player || player->health <= 0 ) {
        lastKnownHealth = 0;
        return;
    }

    int currentHealth = player->health;

    if ( takingFire && gameLocal.time > takingFireUntil ) {
        takingFire = false;
    }

    for ( int i = 0; i < MAX_TRACKED_ATTACKERS; i++ ) {
        if ( recentAttackers[i].clientNum >= 0 &&
             gameLocal.time - recentAttackers[i].lastHitTime > 5000 ) {
            recentAttackers[i].clientNum = -1;
            recentAttackers[i].totalDamage = 0;
        }
    }

    if ( gameLocal.time - lastDamageTime > 2000 ) {
        damageTakenRecently = 0;
    }

    if ( currentHealth < lastKnownHealth && lastKnownHealth > 0 ) {
        int damageAmount = lastKnownHealth - currentHealth;
        lastDamageTime = gameLocal.time;
        damageTakenRecently += damageAmount;
        takingFire = true;
        takingFireUntil = gameLocal.time + bot_awareness.GetInteger();

        idVec3 myPos = player->GetEyePosition();
        idVec3 myForward = player->viewAngles.ToForward();
        int bestAttacker = -1;
        float bestAttackerScore = -1.0f;

        for ( int i = 0; i < gameLocal.numClients; i++ ) {
            if ( i == clientNum ) continue;
            idEntity* ent = gameLocal.entities[i];
            if ( !ent || !ent->IsType( idPlayer::Type ) ) continue;
            idPlayer* other = static_cast<idPlayer*>( ent );
            if ( other->health <= 0 || other->spectating ) continue;
            if ( gameLocal.gameType == GAME_TDM && other->team == player->team ) continue;

            trace_t tr;
            gameLocal.clip.TracePoint( tr, other->GetEyePosition(), myPos, MASK_SHOT_BOUNDINGBOX, other );
            if ( tr.fraction < 1.0f && tr.c.entityNum != clientNum ) continue;

            idVec3 toAttacker = other->GetEyePosition() - myPos;
            float dist = toAttacker.Length();
            if ( dist < 1.0f ) continue;
            toAttacker.Normalize();
            float dot = myForward * toAttacker;
            float score = ( 1.0f - dot ) * 512.0f / dist;

            if ( score > bestAttackerScore ) {
                bestAttackerScore = score;
                bestAttacker = i;
            }
        }

        if ( bestAttacker >= 0 ) {
            int slot = -1;
            int oldestSlot = 0;
            int oldestTime = gameLocal.time;
            for ( int i = 0; i < MAX_TRACKED_ATTACKERS; i++ ) {
                if ( recentAttackers[i].clientNum == bestAttacker ) { slot = i; break; }
                if ( recentAttackers[i].clientNum < 0 ) { slot = i; break; }
                if ( recentAttackers[i].lastHitTime < oldestTime ) {
                    oldestTime = recentAttackers[i].lastHitTime;
                    oldestSlot = i;
                }
            }
            if ( slot < 0 ) slot = oldestSlot;

            if ( recentAttackers[slot].clientNum == bestAttacker ) {
                recentAttackers[slot].totalDamage += damageAmount;
            } else {
                recentAttackers[slot].totalDamage = damageAmount;
            }
            recentAttackers[slot].clientNum = bestAttacker;
            recentAttackers[slot].lastHitTime = gameLocal.time;
        }
    }

    if ( currentHealth > lastKnownHealth ) {
        damageTakenRecently = 0;
    }
    lastKnownHealth = currentHealth;
}

float idBotPlayer::ScoreThreat( idPlayer* target ) {
    if ( !target || !player || target->health <= 0 ) return 0.0f;

    idVec3 myPos = player->GetEyePosition();
    idVec3 toTarget = target->GetEyePosition() - myPos;
    float dist = toTarget.Length();
    if ( dist < 1.0f ) dist = 1.0f;

    float score = 1024.0f / dist;

    for ( int i = 0; i < MAX_TRACKED_ATTACKERS; i++ ) {
        if ( recentAttackers[i].clientNum == target->entityNumber ) {
            float dmgBonus = (float)recentAttackers[i].totalDamage / 25.0f;
            if ( dmgBonus > 4.0f ) dmgBonus = 4.0f;
            score += dmgBonus;
            if ( gameLocal.time - recentAttackers[i].lastHitTime < 1500 ) score += 2.0f;
            break;
        }
    }

    if ( HasLineOfSight( target ) ) score += 1.0f;
    if ( target->health < 40 ) score += 1.5f;
    if ( target == currentEnemy && canSeeEnemy ) score += 3.0f;

    return score;
}


// ============================================================================
// Combat AI
// ============================================================================

bool idBotPlayer::IsValidEnemy( idPlayer* target ) {
    if ( !target ) return false;
    if ( target->entityNumber < 0 || target->entityNumber >= MAX_CLIENTS ) return false;

    idEntity* ent = gameLocal.entities[target->entityNumber];
    if ( ent != target || !ent->IsType( idPlayer::Type ) ) return false;

    if ( target->health <= 0 || target->spectating ) return false;
    if ( target->IsRespawning() ) return false;
    if ( gameLocal.gameType == GAME_TDM && target->team == player->team ) return false;

    return true;
}

idPlayer* idBotPlayer::FindEnemy() {
    if ( !player ) return NULL;

    idPlayer* bestTarget = NULL;
    float bestScore = -1.0f;
    idVec3 myPos = player->GetEyePosition();
    idVec3 myForward = player->viewAngles.ToForward();

    float effectiveFov = bot_fov.GetFloat();
    if ( takingFire ) effectiveFov = 360.0f;
    float fovCos = idMath::Cos( DEG2RAD( effectiveFov * 0.5f ) );

    for ( int i = 0; i < gameLocal.numClients; i++ ) {
        if ( i == clientNum ) continue;
        idEntity* ent = gameLocal.entities[i];
        if ( !ent || !ent->IsType( idPlayer::Type ) ) continue;

        idPlayer* other = static_cast<idPlayer*>( ent );
        if ( !IsValidEnemy( other ) ) continue;

        idVec3 toTarget = other->GetEyePosition() - myPos;
        float dist = toTarget.Length();
        if ( dist < 1.0f || dist > 2048.0f ) continue;

        if ( effectiveFov < 360.0f ) {
            idVec3 dirNorm = toTarget;
            dirNorm.Normalize();
            float dot = myForward * dirNorm;
            if ( dot < fovCos ) continue;
        }

        trace_t tr;
        gameLocal.clip.TracePoint( tr, myPos, other->GetEyePosition(), MASK_SHOT_BOUNDINGBOX, player );
        if ( tr.fraction < 1.0f && tr.c.entityNum != i ) continue;

        float score = ScoreThreat( other );
        if ( score > bestScore ) {
            bestScore = score;
            bestTarget = other;
        }
    }
    return bestTarget;
}

bool idBotPlayer::HasLineOfSight( idPlayer* target ) {
    if ( !target || target->health <= 0 ) return false;

    trace_t tr;
    idVec3 myEye = player->GetEyePosition();
    idVec3 targetPos = target->GetEyePosition();
    gameLocal.clip.TracePoint( tr, myEye, targetPos, MASK_SHOT_BOUNDINGBOX, player );
    return ( tr.fraction >= 1.0f || tr.c.entityNum == target->entityNumber );
}

void idBotPlayer::AimAtTarget( idPlayer* target ) {
    idVec3 myEye = player->GetEyePosition();
    idVec3 targetPos = target->GetEyePosition();

    float inaccuracy = ( 1.0f - bot_aimSkill.GetFloat() ) * 48.0f;
    if ( inaccuracy > 0.0f ) {
        targetPos.x += gameLocal.random.CRandomFloat() * inaccuracy;
        targetPos.y += gameLocal.random.CRandomFloat() * inaccuracy;
        targetPos.z += gameLocal.random.CRandomFloat() * inaccuracy * 0.5f;
    }

    idVec3 dir = targetPos - myEye;
    dir.Normalize();

    float desiredYaw = RAD2DEG( idMath::ATan( dir.y, dir.x ) );
    float desiredPitch = RAD2DEG( -idMath::ASin( dir.z ) );

    float trackSpeed = 0.15f + bot_aimSkill.GetFloat() * 0.55f;
    if ( takingFire ) trackSpeed = idMath::ClampFloat( 0.0f, 1.0f, trackSpeed * 1.5f );

    float yawDiff = idMath::AngleNormalize180( desiredYaw - aimYaw );
    aimYaw = idMath::AngleNormalize360( aimYaw + yawDiff * trackSpeed );

    float pitchDiff = desiredPitch - aimPitch;
    aimPitch = aimPitch + pitchDiff * trackSpeed;
    aimPitch = idMath::ClampFloat( -89.0f, 89.0f, aimPitch );
}

/*
================
idBotPlayer::UpdateCombat

Sets: currentEnemy, canSeeEnemy, aimYaw, aimPitch, wantFire.
Does NOT write to usercmd.

FIRING: wantFire is determined by a fresh 4-gate check every frame.
================
*/
void idBotPlayer::UpdateCombat() {
    if ( !player || player->health <= 0 ) {
        currentEnemy = NULL;
        canSeeEnemy = false;
        wantFire = false;
        return;
    }

    // --- Validate current enemy every frame ---
    if ( currentEnemy && !IsValidEnemy( currentEnemy ) ) {
        if ( bot_debugFire.GetBool() ) {
            gameLocal.Printf( "Bot '%s': enemy invalidated (health=%d), ceasefire\n",
                name.c_str(), currentEnemy ? currentEnemy->health : -1 );
        }
        if ( currentEnemy->health <= 0 ) {
            ceasefireUntil = gameLocal.time + 500;
        }
        currentEnemy = NULL;
        canSeeEnemy = false;
        wantFire = false;
        return;
    }

    // --- Enemy scanning (every 100ms) ---
    if ( gameLocal.time >= enemyScanTime ) {
        idPlayer* newEnemy = FindEnemy();

        if ( newEnemy && newEnemy != currentEnemy ) {
            if ( currentEnemy && canSeeEnemy ) {
                float currentScore = ScoreThreat( currentEnemy );
                float newScore = ScoreThreat( newEnemy );
                if ( newScore > currentScore + 1.5f ) {
                    currentEnemy = newEnemy;
                    canSeeEnemy = true;
                    enemyLostTime = 0;
                    lastFireTime = gameLocal.time + ( bot_reactionTime.GetInteger() / 2 );
                }
            } else {
                currentEnemy = newEnemy;
                canSeeEnemy = true;
                enemyLostTime = 0;
                lastFireTime = gameLocal.time + bot_reactionTime.GetInteger();
            }
        } else if ( !newEnemy && currentEnemy ) {
            if ( enemyLostTime == 0 ) enemyLostTime = gameLocal.time;
            canSeeEnemy = false;
            if ( gameLocal.time - enemyLostTime > 3000 ) {
                currentEnemy = NULL;
                enemyLostTime = 0;
            }
        } else if ( newEnemy ) {
            canSeeEnemy = true;
            enemyLostTime = 0;
        }

        enemyScanTime = gameLocal.time + 100;
    }

    if ( !currentEnemy ) {
        wantFire = false;
        return;
    }

    // --- Aim at target if visible ---
    if ( canSeeEnemy ) {
        AimAtTarget( currentEnemy );
    }

    // === FIRING DECISION — fresh 4-gate check every frame ===
    wantFire = false;

    // Gate 1: Timing
    if ( gameLocal.time <= lastFireTime || gameLocal.time <= ceasefireUntil ) {
        return;
    }

    // Gate 2: Fresh enemy validity (catches deaths between scans)
    if ( !IsValidEnemy( currentEnemy ) ) {
        if ( bot_debugFire.GetBool() ) {
            gameLocal.Printf( "Bot '%s': GATE2 BLOCK — enemy invalid (health=%d)\n",
                name.c_str(), currentEnemy ? currentEnemy->health : -1 );
        }
        ceasefireUntil = gameLocal.time + 500;
        currentEnemy = NULL;
        canSeeEnemy = false;
        return;
    }

    // Gate 3: Fresh line-of-sight (catches LOS loss between scans)
    bool freshLOS = HasLineOfSight( currentEnemy );
    if ( !freshLOS ) {
        if ( bot_debugFire.GetBool() && gameLocal.framenum % 30 == 0 ) {
            gameLocal.Printf( "Bot '%s': GATE3 BLOCK — no LOS to %s\n",
                name.c_str(), currentEnemy->GetUserInfo()->GetString( "ui_name", "?" ) );
        }
        canSeeEnemy = false;
        if ( enemyLostTime == 0 ) {
            enemyLostTime = gameLocal.time;
        }
        return;
    }

    // Gate 3 passed — update canSeeEnemy so combat movement works correctly
    canSeeEnemy = true;

    // Gate 4: Aim accuracy
    idVec3 myEye = player->GetEyePosition();
    idVec3 toEnemy = currentEnemy->GetEyePosition() - myEye;
    toEnemy.Normalize();

    idAngles currentAim( aimPitch, aimYaw, 0.0f );
    idVec3 aimDir = currentAim.ToForward();
    float aimDot = aimDir * toEnemy;

    float fireThreshold = 0.97f + bot_aimSkill.GetFloat() * 0.02f;
    if ( aimDot > fireThreshold ) {
        wantFire = true;
        if ( bot_debugFire.GetBool() && gameLocal.framenum % 30 == 0 ) {
            gameLocal.Printf( "Bot '%s': GATE4 PASS — wantFire=true (dot=%.4f thresh=%.4f)\n",
                name.c_str(), aimDot, fireThreshold );
        }
    }
}


void idBotPlayer::ComputeCombatMovement() {
    if ( !currentEnemy || !canSeeEnemy || !player ) {
        combatForwardMove = 0;
        combatSideMove = 0;
        return;
    }

    idVec3 myPos = player->GetPhysics()->GetOrigin();
    idVec3 enemyPos = currentEnemy->GetPhysics()->GetOrigin();
    idVec3 toEnemy = enemyPos - myPos;
    toEnemy.z = 0.0f;
    float dist = toEnemy.Length();
    float idealDist = bot_combatDist.GetFloat();

    if ( dist < idealDist * 0.5f )       combatForwardMove = -80;
    else if ( dist < idealDist * 0.75f ) combatForwardMove = -40;
    else if ( dist > idealDist * 1.5f )  combatForwardMove = 100;
    else if ( dist > idealDist * 1.2f )  combatForwardMove = 50;
    else                                 combatForwardMove = 0;

    if ( gameLocal.time >= nextStrafeChange ) {
        strafeDir = ( gameLocal.random.RandomFloat() > 0.5f ) ? 1 : -1;
        nextStrafeChange = gameLocal.time + 800 + gameLocal.random.RandomInt( 1200 );
    }
    combatSideMove = strafeDir * 80;

    // Bot/player avoidance
    idVec3 avoidDir = vec3_zero;
    float avoidRadius = 96.0f;

    for ( int i = 0; i < gameLocal.numClients; i++ ) {
        if ( i == clientNum ) continue;
        idEntity* ent = gameLocal.entities[i];
        if ( !ent || !ent->IsType( idPlayer::Type ) ) continue;
        idPlayer* other = static_cast<idPlayer*>( ent );
        if ( other->health <= 0 || other->spectating ) continue;

        idVec3 toOther = other->GetPhysics()->GetOrigin() - myPos;
        toOther.z = 0.0f;
        float otherDist = toOther.Length();

        if ( otherDist < avoidRadius && otherDist > 1.0f ) {
            float pushStrength = 1.0f - ( otherDist / avoidRadius );
            toOther.Normalize();
            avoidDir -= toOther * pushStrength;
        }
    }

    if ( avoidDir.LengthSqr() > 0.01f ) {
        avoidDir.Normalize();
        idVec3 fwd, right;
        idAngles( 0.0f, aimYaw, 0.0f ).ToVectors( &fwd, &right, NULL );
        float avoidRight = avoidDir * right;
        float avoidFwd = avoidDir * fwd;
        combatSideMove = idMath::ClampChar( combatSideMove + (int)( avoidRight * 100.0f ) );
        combatForwardMove = idMath::ClampChar( combatForwardMove + (int)( avoidFwd * 80.0f ) );
    }
}


void idBotPlayer::Shutdown() {
    if ( active && clientNum >= 0 ) {
        gameLocal.ServerClientDisconnect( clientNum );
        active = false;
        player = NULL;
        aas = NULL;
        currentEnemy = NULL;
        clientNum = -1;
    }
}

// ============================================================================
// idBotManager
// ============================================================================

idBotManager::idBotManager() { numActiveBots = 0; }
idBotManager::~idBotManager() { Shutdown(); }
void idBotManager::Init() { numActiveBots = 0; }
void idBotManager::Shutdown() { RemoveAllBots(); }

void idBotManager::Think() {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() ) bots[i].Think();
    }
}

int idBotManager::FindFreeClientSlot() const {
    for ( int i = MAX_CLIENTS - 1; i >= 0; i-- ) {
        if ( gameLocal.entities[i] == NULL ) {
            bool usedByBot = false;
            for ( int b = 0; b < MAX_BOTS; b++ ) {
                if ( bots[b].IsActive() && bots[b].GetClientNum() == i ) {
                    usedByBot = true; break;
                }
            }
            if ( !usedByBot ) return i;
        }
    }
    return -1;
}

int idBotManager::FindFreeBotSlot() const {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( !bots[i].IsActive() ) return i;
    }
    return -1;
}

bool idBotManager::AddBot( const char* name ) {
    int botSlot = FindFreeBotSlot();
    if ( botSlot < 0 ) {
        gameLocal.Printf( "Maximum number of bots reached (%d)\n", MAX_BOTS );
        return false;
    }
    int clientSlot = FindFreeClientSlot();
    if ( clientSlot < 0 ) {
        gameLocal.Printf( "No free client slots for bot\n" );
        return false;
    }

    const char* botName = name;
    if ( !botName || !botName[0] ) botName = va( "Bot_%d", numActiveBots );

    bots[botSlot].Init( clientSlot, botName );
    if ( bots[botSlot].IsActive() ) {
        numActiveBots++;
        return true;
    }
    return false;
}

void idBotManager::RemoveBot( int clientNum ) {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() && bots[i].GetClientNum() == clientNum ) {
            bots[i].Shutdown();
            numActiveBots--;
            gameLocal.Printf( "Removed bot at client slot %d\n", clientNum );
            return;
        }
    }
    gameLocal.Printf( "No bot found at client slot %d\n", clientNum );
}

void idBotManager::RemoveAllBots() {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() ) bots[i].Shutdown();
    }
    numActiveBots = 0;
}

bool idBotManager::IsBot( int clientNum ) const {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() && bots[i].GetClientNum() == clientNum ) return true;
    }
    return false;
}
