// The constructor-valued index precedes another index and has a dependent type.
Nat := @{ zero:*; succ:*->*; };
List := \A:@ => @{ nil:*; cons:A->*->*; };
Vec := \A:@ => @\n:Nat => {
	nil:* Nat.zero;
	cons:(k:Nat)->A->* k->* (Nat.succ k);
};
Rel := \A:@ => @\n:Nat => @\v:Vec A n => @\tag:Nat => {
	cons:(k:Nat)->(h:A)->(t:Vec A k)->(tag:Nat)->
		* (Nat.succ k) ((Vec A).cons k h t) tag;
};
use := \A:@ => \k:Nat => \h:A => \t:Vec A k =>
	\f:Vec A k->Nat => \tag:Nat =>
	\p:Rel A (Nat.succ k) ((Vec A).cons k h t) tag => p
	@(size values mark self => Nat)
	@cons j a b mark => f b;
use :: (A:@)->(k:Nat)->(h:A)->(t:Vec A k)->(Vec A k->Nat)->
	(tag:Nat)->Rel A (Nat.succ k) ((Vec A).cons k h t) tag->Nat;
main := use Nat Nat.zero (Nat.succ Nat.zero) (Vec Nat).nil
	&(\v:Vec Nat Nat.zero => Nat.succ Nat.zero) Nat.zero
	((Rel Nat).cons Nat.zero (Nat.succ Nat.zero) (Vec Nat).nil Nat.zero);
last_eq := #Act main;
last_eq :: main == (Nat.succ Nat.zero);
