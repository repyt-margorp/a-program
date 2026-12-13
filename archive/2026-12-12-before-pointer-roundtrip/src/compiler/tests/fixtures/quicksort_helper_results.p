// Consumers of the unchanged original helper definitions.
#import Bool;
#import Nat;
#import List;
#import LT;
#import SizedList;
#import Measured;
#import Partition;
#import partitionLower;
#import partitionUpper;
#import partitionByDecision;
#import partition;
#import measure;
#import append;

values := \size : Nat => \xs : SizedList Bool size =>
	xs @(at self => List Bool)
		@nil => (List Bool).nil
		@cons n head tail => (List Bool).cons head *tail;

Snapshot := @{
	snapshot : Nat -> List Bool -> Nat -> List Bool -> *;
};

partView := \bound : Nat => \p : Partition Bool bound =>
	p @(self => Snapshot)
		@parts lowerSize lower upperSize upper lowerBound upperBound =>
			Snapshot.snapshot lowerSize (values lowerSize lower)
				upperSize (values upperSize upper);

measuredView := \m : Measured Bool =>
	m @(self => Snapshot) @measured n xs =>
		Snapshot.snapshot n (values n xs) Nat.zero (List Bool).nil;

// Observe the actual strict-size witnesses, including distinct proofs with
// identical endpoints. This preserves constructor choices and recursive data.
LTObservation := @{
	step : Nat -> *;
	weakenRight : Nat -> Nat -> * -> *;
	lift : Nat -> Nat -> * -> *;
};
observeLT := \left : Nat => \right : Nat => \proof : LT left right =>
	proof @(lo hi self => LTObservation)
		@step n => LTObservation.step n
		@weakenRight m n prior => LTObservation.weakenRight m n *prior
		@lift m n prior => LTObservation.lift m n *prior;
Bounds := @{ bounds : LTObservation -> LTObservation -> *; };
observeBounds := \bound : Nat => \p : Partition Bool bound =>
	p @(self => Bounds)
		@parts lowerSize lower upperSize upper lowerBound upperBound =>
			Bounds.bounds (observeLT lowerSize (Nat.succ bound) lowerBound)
				(observeLT upperSize (Nat.succ bound) upperBound);

one := Nat.succ Nat.zero;
two := Nat.succ one;
empty := (SizedList Bool).nil;
singleton := (SizedList Bool).cons Nat.zero Bool.true empty;
mixed := (SizedList Bool).cons one Bool.false singleton;
nil := (List Bool).nil;
yes := (List Bool).cons Bool.true nil;
no := (List Bool).cons Bool.false nil;
both := (List Bool).cons Bool.false yes;
base := (Partition Bool Nat.zero).parts Nat.zero empty Nat.zero empty
	(LT.step Nat.zero) (LT.step Nat.zero);
// Positive Nat instances for the bound/field rejection controls.
nat_base := (Partition Nat Nat.zero).parts
	Nat.zero (SizedList Nat).nil Nat.zero (SizedList Nat).nil
	(LT.step Nat.zero) (LT.step Nat.zero);
nat_base :: Partition Nat Nat.zero;
nat_fields := (Partition Nat one).parts
	one ((SizedList Nat).cons Nat.zero Nat.zero (SizedList Nat).nil)
	Nat.zero (SizedList Nat).nil
	(LT.step one) (LT.weakenRight Nat.zero one (LT.step Nat.zero));
nat_fields :: Partition Nat one;
le := \x : Bool => \y : Bool =>
	x @false => Bool.true @true => y;

lower_result := partView one (partitionLower Bool Bool.true Nat.zero base);
lower_expected := Snapshot.snapshot one yes Nat.zero nil;
upper_result := partView one (partitionUpper Bool Bool.true Nat.zero base);
upper_expected := Snapshot.snapshot Nat.zero nil one yes;
decision_lower_result := partView one
	(partitionByDecision Bool Bool.true Nat.zero Bool.true base);
decision_lower_expected := lower_expected;
decision_upper_result := partView one
	(partitionByDecision Bool Bool.true Nat.zero Bool.false base);
decision_upper_expected := upper_expected;
partition_empty_result := partView Nat.zero
	(partition Bool (&le) Bool.false Nat.zero empty);
partition_empty_expected := Snapshot.snapshot Nat.zero nil Nat.zero nil;
partition_mixed_result := partView two
	(partition Bool (&le) Bool.false two mixed);
partition_mixed_expected := Snapshot.snapshot one no one yes;
measure_empty_result := measuredView (measure Bool nil);
measure_empty_expected := partition_empty_expected;
measure_nonempty_result := measuredView (measure Bool both);
measure_nonempty_expected := Snapshot.snapshot two both Nat.zero nil;
append_empty_result := append Bool nil yes;
append_empty_expected := yes;
append_nonempty_result := append Bool no yes;
append_nonempty_expected := both;
step := LTObservation.step Nat.zero;
lift := LTObservation.lift Nat.zero one step;
weaken := LTObservation.weakenRight Nat.zero one step;
bounds_lower_result := observeBounds one
	(partitionLower Bool Bool.true Nat.zero base);
bounds_lower_expected := Bounds.bounds lift weaken;
bounds_upper_result := observeBounds one
	(partitionUpper Bool Bool.true Nat.zero base);
bounds_upper_expected := Bounds.bounds weaken lift;
bounds_mixed_result := observeBounds two
	(partition Bool (&le) Bool.false two mixed);
bounds_mixed_expected := Bounds.bounds
	(LTObservation.lift Nat.zero two weaken)
	(LTObservation.weakenRight one two lift);
bounds_mixed_wrong := Bounds.bounds
	(LTObservation.weakenRight one two lift)
	(LTObservation.lift Nat.zero two weaken);
