// Acc recursion through an indexed list; explicit outer motive only.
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

copy:=\size:Nat=>\access:Acc Nat LT size=>access @(current self=>SizedList Bool current->List Bool) @acc current down=>(\input:SizedList Bool current=>input @nil=>(List Bool).nil @cons n pivot tail=>(List Bool).cons pivot (*down n (LT.step n) tail));
copy::(size:Nat)->Acc Nat LT size->SizedList Bool size->List Bool;
one:=Nat.succ Nat.zero;two:=Nat.succ one;
values:=(SizedList Bool).cons one Bool.true ((SizedList Bool).cons Nat.zero Bool.false (SizedList Bool).nil);
main:=copy two (natAccessible two) values;main::List Bool;
expected:=(List Bool).cons Bool.true ((List Bool).cons Bool.false (List Bool).nil);
empty_expected:=(List Bool).nil;
