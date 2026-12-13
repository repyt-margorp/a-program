// Acc/QuickSort dependency closure from the archived sorted-proof-provider.p.
// Algorithm definitions and authored expectations are retained unchanged.
// The archived C implementation is not linked.

Bool := @{
	true : *;
	false : *;
};

Nat := @{
	zero : *;
	succ : * -> *;
};

List := \A : @ => @{
	nil : *;
	cons : A -> * -> *;
};

natLessOrEqual := \left : Nat =>
	left @zero => (\right : Nat => Bool.true)
		@succ leftPredecessor =>
			(\right : Nat =>
				right @zero => Bool.false
					@succ rightPredecessor =>
						*leftPredecessor rightPredecessor);

natLessOrEqual :: Nat -> Nat -> Bool;

LT :=
	@\left : Nat =>
	@\right : Nat =>
	{
		step : (n : Nat) -> * n (Nat.succ n);
		weakenRight : (m : Nat) -> (n : Nat) -> * m n ->
			* m (Nat.succ n);
		lift : (m : Nat) -> (n : Nat) -> * m n ->
			* (Nat.succ m) (Nat.succ n);
	};

Acc := \A : @ => \R : A -> A -> @ => @\subject : A => {
	acc : (x : A) -> ((y : A) -> R y x -> * y) -> * x;
};

accessibleSucc := \n : Nat => \proof : Acc Nat LT n =>
	proof @acc current down =>
		(Acc Nat LT).acc (Nat.succ current)
			&(\y : Nat => \edge : LT y (Nat.succ current) =>
				edge @step k => proof
					@weakenRight m k prior => down m prior
					@lift m k prior => *down m prior);

accessibleSucc :: (n : Nat) -> Acc Nat LT n -> Acc Nat LT (Nat.succ n);

natAccessible := \n : Nat =>
	n @zero =>
		(Acc Nat LT).acc Nat.zero
				&(\y : Nat => \edge : LT y Nat.zero =>
					edge @step k => Nat.zero
						@weakenRight m k prior => Nat.zero
						@lift m k prior => Nat.zero)
		@succ k => accessibleSucc k *k;

natAccessible :: (n : Nat) -> Acc Nat LT n;

// Ordinary Acc consumer; the original accessibility definitions above are unchanged.
main := natAccessible;

height := \n:Nat=>\access:Acc Nat LT n=>access @(at self=>Nat) @acc current down=>
	(current @zero=>Nat.zero @succ k=>Nat.succ (*down k (LT.step k)));
height::(n:Nat)->Acc Nat LT n->Nat;
zero_result:=height Nat.zero (natAccessible Nat.zero);
one_result:=height (Nat.succ Nat.zero) (natAccessible (Nat.succ Nat.zero));
two_result:=height (Nat.succ (Nat.succ Nat.zero)) (natAccessible (Nat.succ (Nat.succ Nat.zero)));
zero_expected:=Nat.zero;
one_expected:=Nat.succ Nat.zero;
two_expected:=Nat.succ (Nat.succ Nat.zero);
