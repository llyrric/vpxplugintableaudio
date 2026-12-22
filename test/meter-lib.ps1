Add-Type @"
using System;using System.Runtime.InteropServices;
[ComImport,Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]class En{}
[Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IEn{int a();[PreserveSig]int Def(int f,int r,out IDev d);}
[Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IDev{[PreserveSig]int Act(ref Guid i,int c,IntPtr p,[MarshalAs(UnmanagedType.IUnknown)]out object o);}
[Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IMgr{int a();int b();[PreserveSig]int Enum(out ISE e);}
[Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface ISE{[PreserveSig]int Count(out int n);[PreserveSig]int Get(int i,out ISC s);}
[Guid("bfb7ff88-7239-4fc9-8fa2-07c950be9c6d"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface ISC{int a();int b();int c();int d();int e();int f();int g();int h();int i();int j();int k();[PreserveSig]int Pid(out uint p);}
[Guid("C02216F6-8C67-4B5B-9D00-D008E73E0064"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IMet{[PreserveSig]int Peak(out float p);}
public static class Met{public static float Peak(uint pid){IDev d;((IEn)new En()).Def(0,0,out d);var g=typeof(IMgr).GUID;object o;d.Act(ref g,23,IntPtr.Zero,out o);ISE e;((IMgr)o).Enum(out e);int n;e.Count(out n);float m=-1;for(int i=0;i<n;i++){ISC s;e.Get(i,out s);uint p;s.Pid(out p);if(p==pid){float v;((IMet)s).Peak(out v);m=Math.Max(m,v);}}return m;}}
"@
