using Depot;

namespace Freight;

public class Note { }
public class Relay : Hub.IPair<Cargo, Note>, Hub.IPair<Note, Cargo>, Hub.IBox<Note> { }
public class Adapter : Stamped<Note> { }
public class Alternate : Stamped<Cargo> { }
public class Alias : Hub.ITag<Cargo>, Hub.IPair<Note, Cargo> { }
public class Matrix : Hub.ITag<Cargo[,]>, Hub.ITag<Note[][]> { }
public class Nested : Hub.ITag<Hub.Box<Note>>, Hub.IPair<Hub.Box<Cargo>, Hub.Box<Note>> { }
public class Scalars : Hub.IPair<int, string>, Hub.ITag<int> { }
public class Ranks : Hub.IBox<int>, Hub.ITag<int[,]>, Hub.ITag<long[]> { }
internal class Secret { }
internal class Concealed : Hub.ITag<Secret> { }
