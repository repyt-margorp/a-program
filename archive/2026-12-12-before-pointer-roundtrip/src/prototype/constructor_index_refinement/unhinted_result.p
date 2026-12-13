// The late alias check must not supply a checking hint to the original use.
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
use := \A:@ => \P:List A->@ => \Q:A->List A->@ =>
	\g:(h:A)->(xs:List A)->P xs->Q h ((List A).cons h xs) =>
	\k:Nat => \h:A => \t:Vec A k =>
	\ih:(xs:List A)->Rel A k t xs->P xs =>
	\ys:List A => \p:Rel A (Nat.succ k) ((Vec A).cons k h t) ys => p
	@cons j a b xs prior => g a xs (ih xs prior);
verified := use;
verified :: (A:@)->(P:List A->@)->(Q:A->List A->@)->
	((h:A)->(xs:List A)->P xs->Q h ((List A).cons h xs))->
	(k:Nat)->(h:A)->(t:Vec A k)->
	((xs:List A)->Rel A k t xs->P xs)->(ys:List A)->
	Rel A (Nat.succ k) ((Vec A).cons k h t) ys->Q h ys;
