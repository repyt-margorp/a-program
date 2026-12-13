// An ordinary indexed graph for an opaque total function, without @f syntax.
Bool := @{false:*;true:*;};
EtaGraph := \f:Bool->Bool => @\input:Bool => @\output:Bool => {
	call:(x:Bool)->* x (#EXTRACT (f x));
};
eta_complete := \f:Bool->Bool => \x:Bool => (EtaGraph (&f)).call x;
eta_complete :: (f:Bool->Bool)->(x:Bool)->EtaGraph (&f) x (#EXTRACT (f x));
eta_sound := \f:Bool->Bool => \x:Bool => \y:Bool => \g:EtaGraph (&f) x y =>
	g @(input output self => (#EXTRACT (f input)) == output)
	@call value => #Act (#EXTRACT (f value));
eta_sound :: (f:Bool->Bool)->(x:Bool)->(y:Bool)->EtaGraph (&f) x y->(#EXTRACT (f x)) == y;
eta_transport := \f:Bool->Bool => \x:Bool => \y:Bool => \g:EtaGraph (&f) x y =>
	\P:Bool->@ => \value:P (#EXTRACT (f x)) =>
	#trr (#EXTRACT ((#Act P) (#EXTRACT (f x)) y (eta_sound (&f) x y g))) value;
eta_transport :: (f:Bool->Bool)->(x:Bool)->(y:Bool)->EtaGraph (&f) x y->
	(P:Bool->@)->P (#EXTRACT (f x))->P y;
