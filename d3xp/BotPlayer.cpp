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
}

idBotPlayer::~idBotPlayer() {
    Shutdown();
}

idCVar bot_showLag( "bot_showLag", "0", CVAR_GAME | CVAR_BOOL, "show lag icon on bots for debugging" );

void idBotPlayer::Init( int botClientNum, const char* botName ) {
    clientNum = botClientNum;
    name = botName;
    active = true;
    player = NULL;

    const char* guid = va( "bot_%d", botClientNum );
    gameLocal.ServerClientConnect( botClientNum, guid );

    // Set userinfo AFTER ServerClientConnect (which clears it)
    idDict userInfo;
    userInfo.Set( "ui_name", botName );
    userInfo.Set( "ui_skin", "skins/characters/player/marine_mp_red" );
    userInfo.Set( "ui_team", "" );
    userInfo.Set( "ui_model", "model_mp_marine" );
    userInfo.Set( "ui_model_head", "model_mp_head_bald" );
    gameLocal.SetUserInfo( botClientNum, userInfo, false, false );

    // Spawn the player entity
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

    // Verify the player entity is still valid
    if ( gameLocal.entities[clientNum] == NULL || gameLocal.entities[clientNum] != player ) {
        player = NULL;
        active = false;
        return;
    }

    // Force ping to 0 so bots don't show lag icon
    //gameLocal.mpGame.playerState[clientNum].ping = 0;
    gameLocal.mpGame.SetPlayerPing( clientNum, 0 );


    // Skip if player is spectating (dead, waiting to respawn, etc.)
    if ( player->spectating ) {
        return;
    }

    // Feed a minimal (empty) usercmd — bot stands still for now.
    // AI-driven movement will be added later.
    usercmd_t cmd;
    memset( &cmd, 0, sizeof( cmd ) );
    cmd.gameTime = gameLocal.time;
    cmd.gameFrame = gameLocal.framenum;

    // Write directly into the game's usercmd array.
    // The player entity reads from this during its own Think().
    gameLocal.usercmds[clientNum] = cmd;

    // Clear lag icon unless we're debugging
    if ( !bot_showLag.GetBool() ) {
        player->isLagged = false;
    }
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
    // Search from the top down to avoid conflicting with real players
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

