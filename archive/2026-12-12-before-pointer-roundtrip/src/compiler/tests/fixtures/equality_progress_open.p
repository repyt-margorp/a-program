id := \A:#U2 => A;
ap := \A:#U2 => \B:#U2 => \p:A==B => #EXTRACT ((#Act id) A B p);
T := (A:#U2)->(B:#U2)->(p:A==B)->A->B;
before := \A:#U2 => \B:#U2 => \p:A==B => \x:A => #trr (ap A B p) x;
after := \A:#U2 => \B:#U2 => \p:A==B => \x:A => #trr p x;
witness := #Act before;
after :: T;
witness :: before == after;
