// Actual archived QuickSort with explicit generalized motives.
// Intermediate computation control; original omitted inference remains required.
// No archived C code, assumed proof or host sorting implementation is used.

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

accessibleSucc := \n:Nat=>\proof:Acc Nat LT n=>
	proof @(current self=>Acc Nat LT (Nat.succ current)) @acc current down=>
	(Acc Nat LT).acc (Nat.succ current) &(\y:Nat=>\edge:LT y (Nat.succ current)=>
		(edge @(left right self=>(right @(at=>@)
			@zero=>Nat
			@succ k=>((d:(a:Nat)->LT a k->Acc Nat LT a)->
				(ih:(a:Nat)->LT a k->Acc Nat LT (Nat.succ a))->Acc Nat LT k->Acc Nat LT left)))
			@step k=>&(\d:(a:Nat)->LT a k->Acc Nat LT a=>
				\ih:(a:Nat)->LT a k->Acc Nat LT (Nat.succ a)=>\p:Acc Nat LT k=>p)
			@weakenRight m k prior=>&(\d:(a:Nat)->LT a k->Acc Nat LT a=>
				\ih:(a:Nat)->LT a k->Acc Nat LT (Nat.succ a)=>\p:Acc Nat LT k=>d m prior)
			@lift m k prior=>&(\d:(a:Nat)->LT a k->Acc Nat LT a=>
				\ih:(a:Nat)->LT a k->Acc Nat LT (Nat.succ a)=>\p:Acc Nat LT k=>ih m prior))
			down &*down ((Acc Nat LT).acc current &down));
accessibleSucc :: (n:Nat)->Acc Nat LT n->Acc Nat LT (Nat.succ n);
natAccessible := \n:Nat=>n @(self=>Acc Nat LT self)
	@zero=>(Acc Nat LT).acc Nat.zero &(\y:Nat=>\edge:LT y Nat.zero=>
		edge @(left right self=>(right @(at=>@) @zero=>Acc Nat LT left @succ k=>Nat))
			@step k=>Nat.zero @weakenRight m k prior=>Nat.zero @lift m k prior=>Nat.zero)
	@succ k=>accessibleSucc k *k;
natAccessible :: (n:Nat)->Acc Nat LT n;

SizedList := \A : @ => @\size : Nat => {
	nil : * Nat.zero;
	cons : (n : Nat) -> A -> * n -> * (Nat.succ n);
};

Measured := \A : @ => @{
	measured : (n : Nat) -> SizedList A n -> *;
};

Partition := \A : @ => \bound : Nat => @{
	parts :
		(lowerSize : Nat) ->
		(lower : SizedList A lowerSize) ->
		(upperSize : Nat) ->
		(upper : SizedList A upperSize) ->
		LT lowerSize (Nat.succ bound) ->
		LT upperSize (Nat.succ bound) -> *;
};

partitionLower := \A : @ => \head : A => \size : Nat =>
	\partitioned : Partition A size =>
		partitioned
			@parts lowerSize lower upperSize upper lowerBound upperBound =>
				(Partition A (Nat.succ size)).parts
					(Nat.succ lowerSize)
					((SizedList A).cons lowerSize head lower)
					upperSize upper
					(LT.lift lowerSize (Nat.succ size) lowerBound)
					(LT.weakenRight upperSize (Nat.succ size) upperBound);

partitionLower :: (A : @) -> A -> (size : Nat) -> Partition A size ->
	Partition A (Nat.succ size);

partitionUpper := \A : @ => \head : A => \size : Nat =>
	\partitioned : Partition A size =>
		partitioned
			@parts lowerSize lower upperSize upper lowerBound upperBound =>
				(Partition A (Nat.succ size)).parts
					lowerSize lower
					(Nat.succ upperSize)
					((SizedList A).cons upperSize head upper)
					(LT.weakenRight lowerSize (Nat.succ size) lowerBound)
					(LT.lift upperSize (Nat.succ size) upperBound);

partitionUpper :: (A : @) -> A -> (size : Nat) -> Partition A size ->
	Partition A (Nat.succ size);

partitionByDecision := \A : @ => \head : A => \size : Nat =>
	\decision : Bool => \partitioned : Partition A size =>
		decision
			@true => partitionLower A head size partitioned
			@false => partitionUpper A head size partitioned;

partitionByDecision :: (A : @) -> A -> (size : Nat) -> Bool ->
	Partition A size -> Partition A (Nat.succ size);

partition := \A : @ => \le : A -> A -> Bool =>
	\pivot : A => \size : Nat => \xs : SizedList A size =>
		xs @(at self => Partition A at) @nil =>
			(Partition A Nat.zero).parts Nat.zero (SizedList A).nil
					Nat.zero (SizedList A).nil
					(LT.step Nat.zero) (LT.step Nat.zero)
		@cons tailSize head tail => {
			decision := le head pivot;
			partitionByDecision A head tailSize decision *tail;
		};

partition :: (A : @) -> (A -> A -> Bool) -> (pivot : A) ->
	(size : Nat) -> SizedList A size -> Partition A size;

measure := \A : @ => \xs : List A =>
	xs @nil => (Measured A).measured Nat.zero (SizedList A).nil
		@cons head tail =>
			(*tail @measured n values =>
				(Measured A).measured (Nat.succ n)
					((SizedList A).cons n head values));

measure :: (A : @) -> List A -> Measured A;

append := \A : @ => \left : List A =>
	left @nil => (\right : List A => right)
		@cons head tail =>
			(\right : List A => (List A).cons head (*tail right));

append :: (A : @) -> List A -> List A -> List A;

quickSortAcc := \A:@=>\le:A->A->Bool=>\size:Nat=>\access:Acc Nat LT size=>
	access @(at self=>SizedList A at->List A) @acc current down=>\input:SizedList A current=>
	(input @(at self=>((d:(m:Nat)->LT m at->Acc Nat LT m)->
		((ih:(m:Nat)->LT m at->SizedList A m->List A)->List A)))
	@nil=>(\d:(m:Nat)->LT m Nat.zero->Acc Nat LT m=>
		\ih:(m:Nat)->LT m Nat.zero->SizedList A m->List A=>(List A).nil)
	@cons tailSize pivot tail=>(\d:(m:Nat)->LT m (Nat.succ tailSize)->Acc Nat LT m=>
		\ih:(m:Nat)->LT m (Nat.succ tailSize)->SizedList A m->List A=>{
			partitioned:=partition A le pivot tailSize tail;
			partitioned @parts lowerSize lower upperSize upper lowerBound upperBound=>{
				lowerResult:=ih lowerSize lowerBound lower;
				upperResult:=ih upperSize upperBound upper;
				append A lowerResult ((List A).cons pivot upperResult);
			};
		})) down &*down;
quickSortAcc :: (A:@)->(A->A->Bool)->(size:Nat)->Acc Nat LT size->SizedList A size->List A;

quickSort := \A : @ => \le : A -> A -> Bool => \xs : List A =>
	measure A xs @measured size values =>
		quickSortAcc A le size (natAccessible size) values;

quickSort :: (A : @) -> (A -> A -> Bool) -> List A -> List A;

