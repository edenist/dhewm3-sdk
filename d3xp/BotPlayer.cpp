#include "sys/platform.h"
#include "framework/Game.h"
#include "Game_local.h"
#include "BotPlayer.h"
#include "Player.h"
#include "ai/AAS.h"
#include "Item.h"
#include "tools/compilers/aas/AASFile.h"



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
        InitAAS();
    } else {
        gameLocal.Warning( "Failed to spawn bot '%s' as client %d\n", botName, botClientNum );
        active = false;
    }
}

// ============================================================================
// AAS Navigation
// ============================================================================

void idBotPlayer::InitAAS() {
    aas = NULL;

    // Request the player-sized AAS specifically
    aas = gameLocal.GetAAS( "aas48" );

    // Fallback: try any available AAS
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

    // Verify we can locate ourselves in the AAS
    int currentArea = aas->PointReachableAreaNum( currentPos, searchBounds, AREA_REACHABLE_WALK );
    if ( currentArea == 0 ) {
        if ( gameLocal.framenum % 60 == 0 ) {
            gameLocal.Printf( "Bot '%s': can't find self in AAS at %.0f %.0f %.0f\n",
                name.c_str(), currentPos.x, currentPos.y, currentPos.z );
        }
        hasGoal = false;
        return;
    }

    // Collect candidate navigation targets
    idList<idVec3> candidates;

    // Add spawn points as candidates
    for ( int i = 0; i < gameLocal.num_entities; i++ ) {
        idEntity* ent = gameLocal.entities[i];
        if ( !ent ) {
            continue;
        }

        const char* classname = ent->spawnArgs.GetString( "classname", "" );
        if ( idStr::Icmp( classname, "info_player_deathmatch" ) == 0 ||
             idStr::Icmp( classname, "info_player_start" ) == 0 ) {
            idVec3 pos = ent->GetPhysics()->GetOrigin();
            int area = aas->PointReachableAreaNum( pos, searchBounds, AREA_REACHABLE_WALK );
            if ( area > 0 ) {
                candidates.Append( pos );
            }
        }
    }

    // Also add item positions as candidates
    for ( int i = 0; i < gameLocal.num_entities; i++ ) {
        idEntity* ent = gameLocal.entities[i];
        if ( !ent ) {
            continue;
        }
        if ( ent->IsType( idItem::Type ) ) {
            idVec3 pos = ent->GetPhysics()->GetOrigin();
            int area = aas->PointReachableAreaNum( pos, searchBounds, AREA_REACHABLE_WALK );
            if ( area > 0 ) {
                candidates.Append( pos );
            }
        }
    }

    // Also try random points around the bot
    for ( int i = 0; i < 10; i++ ) {
        idVec3 randPoint = currentPos;
        randPoint.x += gameLocal.random.CRandomFloat() * 1024.0f;
        randPoint.y += gameLocal.random.CRandomFloat() * 1024.0f;
        int area = aas->PointReachableAreaNum( randPoint, searchBounds, AREA_REACHABLE_WALK );
        if ( area > 0 ) {
            candidates.Append( randPoint );
        }
    }

    if ( candidates.Num() == 0 ) {
        gameLocal.Printf( "Bot '%s': no valid goal candidates found!\n", name.c_str() );
        hasGoal = false;
        return;
    }

    // Pick a random candidate that we can actually route to
    int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP
                    | TFL_JUMP | TFL_AIR | TFL_TELEPORT | TFL_ELEVATOR;

    for ( int attempt = 0; attempt < 20; attempt++ ) {
        int idx = gameLocal.random.RandomInt( candidates.Num() );
        float distSq = ( candidates[idx] - currentPos ).LengthSqr();

        if ( distSq < 256.0f * 256.0f && attempt < 10 ) {
            continue;  // Prefer distant goals for first 10 attempts
        }

        int candidateArea = aas->PointReachableAreaNum( candidates[idx], searchBounds, AREA_REACHABLE_WALK );
        if ( candidateArea == 0 ) {
            continue;
        }

        // Verify route exists BEFORE committing to the goal
        int travelTime = 0;
        idReachability *reach = NULL;
        if ( !aas->RouteToGoalArea( currentArea, currentPos, candidateArea, travelFlags, travelTime, &reach ) ) {
            continue;  // Can't reach this area, skip it
        }

        goalPosition = candidates[idx];
        goalAreaNum = candidateArea;
        hasGoal = true;

        if ( gameLocal.framenum % 30 == 0 ) {
            gameLocal.Printf( "Bot '%s': new goal at %.0f %.0f %.0f (area %d, travel %d)\n",
                name.c_str(), goalPosition.x, goalPosition.y, goalPosition.z,
                goalAreaNum, travelTime );
        }
        return;
    }

    // All attempts failed
    hasGoal = false;
}


bool idBotPlayer::CheckStuck() {
    if ( gameLocal.time - lastMoveCheckTime < 1000 ) {
        return false;
    }

    idVec3 currentPos = player->GetPhysics()->GetOrigin();
    float movedSq = ( currentPos - lastPosition ).LengthSqr();

    lastPosition = currentPos;
    lastMoveCheckTime = gameLocal.time;

    if ( movedSq < 32.0f * 32.0f ) {
        stuckCounter++;
        if ( stuckCounter >= 3 ) {
            stuckCounter = 0;
            gameLocal.Printf( "Bot '%s': stuck, picking new goal.\n", name.c_str() );
            return true;
        }
    } else {
        stuckCounter = 0;
    }

    return false;
}

// ============================================================================
// Movement
// ============================================================================

void idBotPlayer::Think() {
    if ( !active || !player ) {
        return;
    }

    if ( gameLocal.entities[clientNum] == NULL || gameLocal.entities[clientNum] != player ) {
        player = NULL;
        active = false;
        return;
    }

    gameLocal.mpGame.SetPlayerPing( clientNum, 0 );
    player->isLagged = false;

    if ( player->spectating ) {
        return;
    }

    if ( gameLocal.framenum % 60 == 0 ) {
        idVec3 pos = player->GetPhysics()->GetOrigin();
        gameLocal.Printf( "Bot '%s': pos %.0f %.0f %.0f, hasGoal %d, aas %s\n",
            name.c_str(), pos.x, pos.y, pos.z,
            hasGoal ? 1 : 0,
            aas ? "yes" : "no" );
    }

    if ( aas ) {
        UpdateMovementAAS();
    } else {
        UpdateMovement();
    }
}

void idBotPlayer::UpdateMovementAAS() {
    idVec3 currentPos = player->GetPhysics()->GetOrigin();
    idBounds searchBounds( idVec3( -128, -128, -128 ), idVec3( 128, 128, 128 ) );
    int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP | TFL_JUMP | TFL_AIR | TFL_TELEPORT | TFL_ELEVATOR;

    if ( CheckStuck() ) {
        hasGoal = false;
        nextGoalTime = gameLocal.time + 1000;
    }

    if ( !hasGoal && gameLocal.time >= nextGoalTime ) {
        PickNewGoal();
        if ( !hasGoal ) {
            nextGoalTime = gameLocal.time + 3000;
            // Even without a goal, wander forward
            BuildMoveCmd( currentYaw );
            return;
        }
        nextGoalTime = gameLocal.time + 500;
    }

    if ( !hasGoal ) {
        BuildMoveCmd( currentYaw );
        return;
    }

    // Check if we reached the goal
    idVec3 goalDelta = goalPosition - currentPos;
    goalDelta.z = 0.0f;
    if ( goalDelta.LengthSqr() < 64.0f * 64.0f ) {
        if ( gameLocal.framenum % 30 == 0 ) {
            gameLocal.Printf( "Bot '%s': reached goal!\n", name.c_str() );
        }
        hasGoal = false;
        nextGoalTime = gameLocal.time + 500;
        return;
    }

    // Get current AAS area
    int currentArea = aas->PointReachableAreaNum( currentPos, searchBounds, AREA_REACHABLE_WALK );
    if ( currentArea == 0 ) {
        if ( gameLocal.framenum % 120 == 0 ) {
            gameLocal.Printf( "Bot '%s': DIAG currentArea=0 at (%.0f %.0f %.0f)\n",
                name.c_str(), currentPos.x, currentPos.y, currentPos.z );
        }
        // Walk toward goal directly
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f;
        dir.Normalize();
        BuildMoveCmd( dir.ToAngles().yaw );
        return;
    }

    // Snap positions into areas (matching idAI::PathToGoal)
    idVec3 org = currentPos;
    aas->PushPointIntoAreaNum( currentArea, org );
    if ( currentArea == 0 ) {
        if ( gameLocal.framenum % 120 == 0 ) {
            gameLocal.Printf( "Bot '%s': DIAG currentArea became 0 after Push\n", name.c_str() );
        }
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f;
        dir.Normalize();
        BuildMoveCmd( dir.ToAngles().yaw );
        return;
    }

    idVec3 goal = goalPosition;
    int goalArea = goalAreaNum;
    aas->PushPointIntoAreaNum( goalArea, goal );
    if ( goalArea == 0 ) {
        if ( gameLocal.framenum % 120 == 0 ) {
            gameLocal.Printf( "Bot '%s': DIAG goalArea became 0 after Push (was %d)\n",
                name.c_str(), goalAreaNum );
        }
        // Goal area invalid after push — walk toward it anyway
        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f;
        dir.Normalize();
        BuildMoveCmd( dir.ToAngles().yaw );
        return;
    }

    // Try AAS pathfinding
    aasPath_t path;
    //int travelFlags = TFL_WALK | TFL_BARRIERJUMP | TFL_WALKOFFLEDGE;
    //int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP | TFL_JUMP | TFL_AIR;
    //int travelFlags = TFL_WALK | TFL_CROUCH | TFL_WALKOFFLEDGE | TFL_BARRIERJUMP | TFL_JUMP | TFL_AIR | TFL_TELEPORT | TFL_ELEVATOR;
    // these are now defined at top of function


    if ( aas->WalkPathToGoal( path, currentArea, org, goalArea, goal, travelFlags ) ) {
        // SUCCESS — follow the AAS path
        idVec3 moveDir = path.moveGoal - currentPos;
        moveDir.z = 0.0f;

        if ( moveDir.LengthSqr() < 1.0f ) {
            BuildMoveCmd( currentYaw );
            return;
        }

        moveDir.Normalize();
        float desiredYaw = moveDir.ToAngles().yaw;

        if ( gameLocal.framenum % 120 == 0 ) {
            gameLocal.Printf( "Bot '%s': AAS path OK, moveGoal=(%.0f %.0f %.0f), yaw=%.0f\n",
                name.c_str(), path.moveGoal.x, path.moveGoal.y, path.moveGoal.z, desiredYaw );
        }

        BuildMoveCmd( desiredYaw );
    } else {
        // FAILED — but DON'T abandon the goal, walk toward it directly
        if ( gameLocal.framenum % 120 == 0 ) {
            // Check if RouteToGoalArea works directly
            int travelTime = 0;
            idReachability *reach = NULL;
            bool routeOK = aas->RouteToGoalArea( currentArea, org, goalArea, travelFlags, travelTime, &reach );
            gameLocal.Printf( "Bot '%s': DIAG WalkPath FAILED curArea=%d goalArea=%d route=%s travelTime=%d\n",
                name.c_str(), currentArea, goalArea,
                routeOK ? "OK" : "FAIL", travelTime );
        }

        idVec3 dir = goalPosition - currentPos;
        dir.z = 0.0f;
        dir.Normalize();
        BuildMoveCmd( dir.ToAngles().yaw );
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

    BuildMoveCmd( targetYaw );
}

void idBotPlayer::BuildMoveCmd( float desiredYaw, bool shouldJump ) {
    float deltaTime = MS2SEC( gameLocal.msec );

    // Smooth turning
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

    // Build usercmd
    usercmd_t cmd;
    memset( &cmd, 0, sizeof( cmd ) );
    cmd.gameTime = gameLocal.time;
    cmd.gameFrame = gameLocal.framenum;
    cmd.forwardmove = 127;

    if ( shouldJump ) {
        cmd.upmove = 127;
    }

    const idAngles& delta = player->GetDeltaViewAngles();
    cmd.angles[0] = ANGLE2SHORT( 0.0f - delta[0] );
    cmd.angles[1] = ANGLE2SHORT( currentYaw - delta[1] );
    cmd.angles[2] = ANGLE2SHORT( 0.0f - delta[2] );

    player->usercmd = cmd;
    gameLocal.usercmds[clientNum] = cmd;
}

bool idBotPlayer::CheckBlocked() {
    if ( !player ) {
        return false;
    }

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

void idBotPlayer::Shutdown() {
    if ( active && clientNum >= 0 ) {
        gameLocal.ServerClientDisconnect( clientNum );
        active = false;
        player = NULL;
        aas = NULL;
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

