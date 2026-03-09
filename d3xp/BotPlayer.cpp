#include "sys/platform.h"
#include "framework/Game.h"
#include "Game_local.h"
#include "BotPlayer.h"
#include "Player.h"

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
    isBlocked = false;
}

idBotPlayer::~idBotPlayer() {
    Shutdown();
}

void idBotPlayer::Init( int botClientNum, const char* botName ) {
    clientNum = botClientNum;
    name = botName;
    active = true;
    player = NULL;

    // Randomize initial facing
    currentYaw = gameLocal.random.RandomFloat() * 360.0f;
    targetYaw = currentYaw;
    turnRate = 180.0f + gameLocal.random.RandomFloat() * 90.0f; // 180-270 deg/sec
    nextDirectionChange = 0;
    dirChangeInterval = 2000 + gameLocal.random.RandomInt( 3000 ); // 2-5 seconds
    isBlocked = false;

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
    } else {
        gameLocal.Warning( "Failed to spawn bot '%s' as client %d\n", botName, botClientNum );
        active = false;
    }
}

void idBotPlayer::Think() {
    if ( !active || !player ) {
        return;
    }

    if ( gameLocal.entities[clientNum] == NULL || gameLocal.entities[clientNum] != player ) {
        player = NULL;
        active = false;
        return;
    }

    // Clear lag indicators
    gameLocal.mpGame.SetPlayerPing( clientNum, 0 );
    player->isLagged = false;

    if ( player->spectating ) {
        return;
    }

    // Run movement AI
    if ( gameLocal.framenum % 60 == 0 ) { // print once per second
        gameLocal.Printf( "Bot '%s' Think running, pos: %.1f %.1f %.1f\n",
            name.c_str(),
            player->GetPhysics()->GetOrigin().x,
            player->GetPhysics()->GetOrigin().y,
            player->GetPhysics()->GetOrigin().z );
    }
    UpdateMovement();
}

bool idBotPlayer::CheckBlocked() {
    if ( !player ) {
        return false;
    }

    // Trace forward from the player's position to see if there's a wall
    idVec3 forward;
    idAngles angles( 0.0f, currentYaw, 0.0f );
    angles.ToVectors( &forward, NULL, NULL );

    idVec3 start = player->GetPhysics()->GetOrigin();
    start.z += 48.0f; // check at waist height

    idVec3 end = start + forward * 80.0f; // check 80 units ahead

    trace_t trace;
    gameLocal.clip.TracePoint( trace, start, end, MASK_SOLID, player );

    return ( trace.fraction < 1.0f );
}

void idBotPlayer::UpdateMovement() {
    int currentTime = gameLocal.time;
    float deltaTime = MS2SEC( gameLocal.msec );

    // Check if we should pick a new direction
    bool blocked = CheckBlocked();

    if ( blocked || currentTime >= nextDirectionChange ) {
        if ( blocked ) {
            // Hit a wall — turn sharply
            targetYaw = currentYaw + 90.0f + gameLocal.random.RandomFloat() * 180.0f;
            nextDirectionChange = currentTime + 500;
        } else {
            // Random wander — pick a new direction
            targetYaw = currentYaw + ( gameLocal.random.RandomFloat() - 0.5f ) * 180.0f;
            nextDirectionChange = currentTime + dirChangeInterval;
            dirChangeInterval = 2000 + gameLocal.random.RandomInt( 3000 );
        }
    }

    // Smoothly turn toward target yaw
    float yawDiff = idMath::AngleNormalize180( targetYaw - currentYaw );
    float maxTurn = turnRate * deltaTime;

    if ( idMath::Fabs( yawDiff ) <= maxTurn ) {
        currentYaw = targetYaw;
    } else if ( yawDiff > 0 ) {
        currentYaw += maxTurn;
    } else {
        currentYaw -= maxTurn;
    }

    currentYaw = idMath::AngleNormalize360( currentYaw );

    // Build the usercmd
    usercmd_t cmd;
    memset( &cmd, 0, sizeof( cmd ) );
    cmd.gameTime = gameLocal.time;
    cmd.gameFrame = gameLocal.framenum;

    // Always move forward
    cmd.forwardmove = 127;

    // Set view angles, compensating for delta view angles (already in degrees)
    const idAngles& delta = player->GetDeltaViewAngles();
    cmd.angles[0] = ANGLE2SHORT( 0.0f - delta[0] );
    cmd.angles[1] = ANGLE2SHORT( currentYaw - delta[1] );
    cmd.angles[2] = ANGLE2SHORT( 0.0f - delta[2] );

    // Write directly to the player's usercmd (critical — RunFrame copies usercmds
    // before entity Think() runs, so writing to the global array alone is too late)
    player->usercmd = cmd;
    gameLocal.usercmds[clientNum] = cmd;
}


void idBotPlayer::Shutdown() {
    if ( active && clientNum >= 0 ) {
        gameLocal.ServerClientDisconnect( clientNum );
        active = false;
        player = NULL;
        clientNum = -1;
    }
}

// ============================================================================
// idBotManager
// ============================================================================

idBotManager::idBotManager() {
    numActiveBots = 0;
}

idBotManager::~idBotManager() {
    Shutdown();
}

void idBotManager::Init() {
    numActiveBots = 0;
}

void idBotManager::Shutdown() {
    RemoveAllBots();
}

void idBotManager::Think() {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() ) {
            bots[i].Think();
        }
    }
}

int idBotManager::FindFreeClientSlot() const {
    for ( int i = MAX_CLIENTS - 1; i >= 0; i-- ) {
        if ( gameLocal.entities[i] == NULL ) {
            bool usedByBot = false;
            for ( int b = 0; b < MAX_BOTS; b++ ) {
                if ( bots[b].IsActive() && bots[b].GetClientNum() == i ) {
                    usedByBot = true;
                    break;
                }
            }
            if ( !usedByBot ) {
                return i;
            }
        }
    }
    return -1;
}

int idBotManager::FindFreeBotSlot() const {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( !bots[i].IsActive() ) {
            return i;
        }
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
    if ( !botName || !botName[0] ) {
        botName = va( "Bot_%d", numActiveBots );
    }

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
        if ( bots[i].IsActive() ) {
            bots[i].Shutdown();
        }
    }
    numActiveBots = 0;
}

bool idBotManager::IsBot( int clientNum ) const {
    for ( int i = 0; i < MAX_BOTS; i++ ) {
        if ( bots[i].IsActive() && bots[i].GetClientNum() == clientNum ) {
            return true;
        }
    }
    return false;
}

