// SPDX-License-Identifier: MIT
class MEVRSkycarLiaraCues extends Actor;

var SkeletalMeshActor Passenger;
var SkeletalMeshComponent Body;
var BioSeqAct_StartConversation ChaseDialogue;
var transient bool bScriptedCueActive;

event function Tick(float DeltaTime)
{
    local BioWorldInfo BioWorld;
    local BioConversation Active;
    local AnimNodeBlend Pose;
    local AnimNodeSequence Background;
    local bool bCue;

    Super.Tick(DeltaTime);
    if (Passenger == None || Body == None)
        return;
    BioWorld = BioWorldInfo(WorldInfo);
    if (!Passenger.bHidden && BioWorld != None && ChaseDialogue != None)
    {
        Active = BioWorld.GetConversation();
        bCue = Active != None &&
            (Active == ChaseDialogue.Conv || Active.m_pKismetStart == ChaseDialogue);
    }
    if (bScriptedCueActive == bCue)
        return;
    Pose = AnimNodeBlend(Body.Animations);
    if (Pose == None)
        return;
    if (bCue)
    {
        Pose.SetBlendTarget(1.0, 0.18);
    }
    else
    {
        Background = AnimNodeSequence(Pose.Children[0].Anim);
        if (Background != None)
            Background.SetPosition(0.0, false);
        Pose.SetBlendTarget(0.0, 0.26);
    }
    bScriptedCueActive = bCue;
}

defaultproperties
{
    bHidden=true
    bCollideActors=false
    bBlockActors=false
}
