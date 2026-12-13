// An explicit motive isolates zero-ambient constructor refinement.
Nat := @{ zero:*; succ:*->*; };
List := \A:@ => @{ nil:*; cons:A->*->*; };
Vec := \A:@ => @\n:Nat => {
	nil:* Nat.zero;
	cons:(k:Nat)->A->* k->* (Nat.succ k);
};
Rel := \A:@ => @\n:Nat => @\v:Vec A n => @\ys:List A => {
	nil:* Nat.zero (Vec A).nil (List A).nil;
	cons:(k:Nat)->(h:A)->(t:Vec A k)->(xs:List A)->* k t xs->
		* (Nat.succ k) ((Vec A).cons k h t) ((List A).cons h xs);
};
use := \A:@ => \P:List A->@ => \base:P (List A).nil =>
	\ys:List A => \p:Rel A Nat.zero (Vec A).nil ys => p
	@(size values original self => P original)
	@nil => base;
verified := use;
verified :: (A:@)->(P:List A->@)->P (List A).nil->
	(ys:List A)->Rel A Nat.zero (Vec A).nil ys->P ys;
