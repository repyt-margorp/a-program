Bool := @{
	true : *;
	false : *;
};

general_decision := \A:@ => \r:A->A->@ => \x:A => \y:A => @\answer:Bool => {
	yes:r x y->* Bool.true;
	no:r y x->* Bool.false;
};

// Original comparator proof: capture the first argument in its source view.
f := \A:@=>\le:A->A->Bool=>\R:A->A->@=>\decide:(x:A)->(y:A)->general_decision A R x y (le x y)=>\h:A=>\pivot:A=>\comparison:(@le) h pivot Bool.true=>((comparison @(bound answer self=>general_decision A R h bound answer) @case0 bound=>decide h bound) @yes proof=>proof);
f :: (A:@)->(le:A->A->Bool)->(R:A->A->@)->((x:A)->(y:A)->general_decision A R x y (le x y))->(h:A)->(pivot:A)->(@le) h pivot Bool.true->R h pivot;
