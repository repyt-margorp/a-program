// Diagnostic: total/pure observation through a nonrecursive product case.
Bool := @{ false:*; true:*; };
Pair := @{ pair:Bool->Bool->*; };
T := (m:#U (#F #TOTAL #empty_effects Bool))->Pair->Bool;
before := \m:#U (#F #TOTAL #empty_effects Bool) => \p:Pair =>
	#EXTRACT (p @pair x y => #BIND (#FORCE m) (\z:Bool => #RETURN y));
after := \m:#U (#F #TOTAL #empty_effects Bool) => \p:Pair =>
	#EXTRACT (p @pair x y => #RETURN y);
before :: T;
after :: T;
witness := #Act before;
witness :: before == after;
