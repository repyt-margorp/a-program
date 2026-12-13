T := #U2;
before := #EXTRACT ((\A:#U2 => A) #U1);
after := #U1;
witness := #Act before;
after :: T;
witness :: before == after;
