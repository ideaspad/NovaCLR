using Vessel;

namespace Bridge;

public class Relay : Container.Packet, Other.IMark, IBasic
{
    public class Local { }
}

public class Tagged : Container.IBlue, IBasic { }

public class Next : Tagged, Container.IGreen { }
