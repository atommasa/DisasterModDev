# Party Follow

`UPartyCollaborationComponent` records the controlled character's recent ground
trajectory and gives follower AI a `Move`, `Hold`, or `Avoid` command. The
component does not move characters directly.

## Formation activation

Party construction and controlled-character switching both configure a fresh
formation. Nearby followers hold their current location until the leader has
actually moved; this prevents spawned party members and reassigned followers
from immediately correcting toward an artificial formation point.

- `FormationActivationMoveDistance`: leader displacement required to activate
  the formation. Default: `30 cm`.
- `FormationActivationHoldMaxDistance`: followers within this leader distance
  hold before activation. Default: `340 cm`.
- Followers farther than the hold distance immediately catch up.
- Avoidance has priority over activation hold, so overlapping characters can
  still move apart safely.

`URPGAISubsystem::ConfigurePartyFollow` is the common entry point:

- `OnPartyConstructed` calls it with activation waiting enabled.
- A real controlled-character handoff calls it with activation waiting enabled.
- An initial possession event before party construction does not falsely count
  as a handoff.

After activation, followers reacquire their trajectory targets and request a
semantic left or right claim from the leader. The existing waiting, avoidance,
and settled-state behavior then proceeds normally.

## Navigation recovery and sampling

The current StateTree adapter also accepts `RetryNavigation`: this is a valid
command to retry target resolution, not a destination. Missing navigation does
not complete the persistent follow action. The movement task briefly retains a
valid old path, expires it after a bounded grace period, and resumes when a safe
candidate becomes available. Formation changes invalidate old movement.

Candidates use the follower's navigation agent and controller filter and must
have a complete reachable path. A blocked lateral row falls back to bounded
centerline samples along the recorded route. No fallback extrapolates through a
wall or creates missing navigation. Avoidance failures publish RetryNavigation
instead of claiming the owner's position is a successful avoidance destination.

The leader caches its latest valid ground location as an unsampled trajectory
tail. Queries include this tail without increasing the history recording rate.
Moving leaders and navigation retries cap target sampling at 0.1 seconds by
default, including assets with a slower general UpdateInterval. Close to the old
endpoint, the mover can refresh a receding goal before the normal repath gates;
NavLink traversal still defers redirection. Parameter details and test limits
are documented in `../StateTree/README.md`.

## Stable sides after a controlled-character switch

For the default formation of two AI followers, configuration compares both
members' signed lateral positions against the new leader's horizontal right
vector. The relatively left member receives Left and the relatively right
member receives Right, including when both start on the same side of the new
leader. Longitudinal order is still based on distance. Lateral separation within
SideSelectionTieThreshold uses stable longitudinal order to break a near tie.
Larger formations retain the existing alternating-side policy.

The world subsystem calls the common private ConfigureFormation policy for
party construction and control handoffs. Target reacquisition requests the
assigned side, including after Waiting/Avoiding, instead of independently
choosing the nearest side again. A blocked side compresses toward the center or
retries navigation. It does not exchange destinations with the other follower.
For activation-waiting formations, this facing-based allocation is provisional.
At the existing movement activation threshold, the leader finalizes both members'
sides together using their current lateral rank relative to the actual departure
direction. The trajectory seed and any short pre-activation history are rebased
to the same frame without changing recorded geometry or longitudinal order.
Activation increments follower revisions so even distant members that already
started catching up discard their provisional movement goals. Pending members
are weak references and are checked against their current leader before use.
This finalization runs once per configured formation, not on later stops or
reversals. Direct SetAsFollower/SetPreferredSide assignments remain explicit.

## Reversals and continuous trajectory frames

A stable Left/Right assignment alone is insufficient when a trajectory reverses.
The raw travel tangent changes sign, which also reverses its cross-product right
vector. Each recorded trajectory segment now carries a LateralRight orientation
aligned with the previous segment. A sharp reversal preserves the physical
lateral direction instead of exchanging the followers' destinations. Normal
corners still rotate the frame along the route.

The unrecorded tail uses the last stored orientation. Followers at different
longitudinal distances therefore use consistent frames even while sampling
oppositely directed segments. Frame history belongs to the leader trajectory,
not to follower query order, and survives waiting/avoidance and history trimming.
A fresh trajectory seeds a provisional frame from the leader's facing.
An activation-waiting formation finalizes that seed from actual departure. TrajectoryTangent remains the raw movement tangent; target
TrajectoryRight describes the frame used by AppliedLateralOffset. Location is
still the authoritative projected destination.

## Stationary arrival notification

RPG Party Follow Move exposes the StateTree OnArrived dispatcher for On Delegate
transitions. It broadcasts once on reaching a resolved Move destination within
AcceptanceRadius, or an accepted Settled rest area, while actual pawn speed is
at most ArrivalSpeedThreshold (5 cm/s by default). Waiting holds, avoidance,
navigation retries, falling and active navigation-link segments do not notify. The target
source marks accepted rest areas explicitly with bIsInRestArea; this flag alone
does not mean that physical movement has stopped.

The task stays Running. Remaining stationary does not repeat the notification;
leaving the arrived condition, a formation change or task re-entry allows a new
arrival. Binding and transition lifecycle guidance are in ../StateTree/README.md.
