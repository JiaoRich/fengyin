using System;
using System.Drawing;
using System.Diagnostics;
using System.Windows.Forms;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Net.NetworkInformation;
using System.Linq;
using System.Security.Cryptography;
using Microsoft.Win32;
using System.Collections.Generic;
class Start : Form {
    readonly string here=AppDomain.CurrentDomain.BaseDirectory;
    readonly ComboBox ip=new ComboBox();
    readonly Label pin=new Label(),msg=new Label();
    readonly Button run=new Button();
    readonly Timer timer=new Timer();
    Process child;
    readonly Button test=new Button();
    readonly Timer poll=new Timer();
    UdpClient probe;
    int requests;
    string checkedCode;
    static int Reply(byte[] b, string code){
        if(b.Length!=16 || b[0]!=70 || b[1]!=89 || b[2]!=48 || b[3]!=49 || b[8]!=1)return 0;
        if(BitConverter.ToUInt32(b,4).ToString()!=code)return -1;
        b[8]=4;b[9]=2;return 1;
    }
    void EndTest(){
        poll.Stop();
        if(probe!=null){probe.Close();probe=null;}
        test.Text="检查手机连接";ip.Enabled=true;
    }
    void Test(){
        if(probe!=null){EndTest();msg.Text="检查已结束。请点击启动局域网版。";return;}
        if(ip.SelectedIndex<0){msg.Text="请先连接家庭网络。";return;}
        try {
            if(Bound()){msg.Text="请先退出正在运行的风吟，再检查手机连接。";return;}
            checkedCode=pin.Text=Code();
            probe=new UdpClient(AddressFamily.InterNetwork);
            probe.ExclusiveAddressUse=true;
            probe.Client.Bind(new IPEndPoint(IPAddress.Parse(ip.Text.Split(' ')[0]),39871));
            ip.Enabled=false;requests=0;test.Text="结束检查";
            msg.Text="等待手机。请用上面的地址和配对码连接。仅检查网络，此时没有声音。";
            poll.Interval=100;poll.Start();
        }catch(Exception ex){EndTest();msg.Text=ex.Message;}
    }
    void Receive(){
        try{
            for(int i=0;probe!=null && i<64 && probe.Available>0;i++){
                IPEndPoint from=new IPEndPoint(IPAddress.Any,0);
                var b=probe.Receive(ref from);
                if(!Private(from.Address))continue;
                int result=Reply(b,checkedCode);
                if(result<0){msg.Text="已收到请求，配对码不对。请重新输入上方八位数字。";continue;}
                if(result==0)continue;
                probe.Send(b,b.Length,from);
                msg.Text="已收到手机请求并回复 "+(++requests)+" 次。手机显示已连接后，点下方启动局域网版。若仍等待，请检查手机网络。";
            }
        }catch(Exception ex){EndTest();msg.Text=ex.Message;}
    }
    static bool Private(IPAddress a){
        byte[] p=a.GetAddressBytes();
        return p.Length==4 && (p[0]==10 || p[0]==192&&p[1]==168 || p[0]==172&&p[1]>=16&&p[1]<=31);
    }
    static string Code(){
        byte[] b=new byte[4];using(var r=RandomNumberGenerator.Create())r.GetBytes(b);
        return (10000000+BitConverter.ToUInt32(b,0)%90000000).ToString();
    }
    Label TextAt(string s,int y,int height,float size){
        Label l=new Label();l.Text=s;l.Location=new Point(26,y);l.Size=new Size(498,height);
        l.Font=new Font("Microsoft YaHei UI",size,FontStyle.Regular,GraphicsUnit.Pixel);
        Controls.Add(l);return l;
    }
    Start(){
        Text="风吟 · 局域网演奏";Font=new Font("Microsoft YaHei UI",17,FontStyle.Regular,GraphicsUnit.Pixel);
        AutoScaleDimensions=new SizeF(96,96); AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        ClientSize=new Size(550,520);BackColor=Color.FromArgb(16,46,42);ForeColor=Color.WhiteSmoke;
        TextAt("风吟    /    手机演奏测试",23,48,27);
        TextAt("电脑地址     请选择与手机同一网络的地址",87,32,17);
        ip.SetBounds(28,122,490,42);ip.DropDownStyle=ComboBoxStyle.DropDownList;
        Controls.Add(ip);
        foreach(var n in NetworkInterface.GetAllNetworkInterfaces().Where(a=>a.OperationalStatus==OperationalStatus.Up).OrderByDescending(a=>a.GetIPProperties().GatewayAddresses.Count))
            foreach(var a in n.GetIPProperties().UnicastAddresses.Where(a=>Private(a.Address)))
                ip.Items.Add(a.Address+"   /   "+n.Name);
        if(ip.Items.Count>0)ip.SelectedIndex=0;
        TextAt("本次配对码",181,32,18);
        pin=TextAt("启动后显示",214,64,34);pin.ForeColor=Color.FromArgb(240,197,151);
        msg=TextAt("请先完全退出原版风吟。只在可信家庭网络使用。",292,80,16);
        run.SetBounds(28,379,490,55);run.Text="启动局域网版";run.FlatStyle=FlatStyle.Flat;run.BackColor=pin.ForeColor;run.ForeColor=BackColor;
        Controls.Add(run);run.Click+=(s,e)=>Launch();
        test.SetBounds(28,444,490,48);test.Text="检查手机连接";test.FlatStyle=FlatStyle.Flat;
        Controls.Add(test);test.Click+=(s,e)=>Test();
        poll.Tick+=(s,e)=>Receive();
        FormClosed+=(s,e)=>EndTest();
        ip.SelectedIndexChanged+=(s,e)=>{checkedCode=null;pin.Text="启动后显示";};
        timer.Interval=900;timer.Tick+=(s,e)=>{
            if(child==null)return;
            if(child.HasExited){timer.Stop();child.Dispose();child=null;test.Enabled=true;ip.Enabled=run.Enabled=true;pin.Text="已停止";msg.Text="测试版已退出。如未能启动，请检查正式版是否已关闭。";return;}
            try{if(Bound()) msg.Text="已监听，手机填入上方地址和配对码。电脑选普通模式、中音萨克斯。结束测试请退出风吟。";}catch{}
        };
    }
    static bool Bound(){return IPGlobalProperties.GetIPGlobalProperties().GetActiveUdpListeners().Any(x=>x.Port==39871);}
    static bool Valid(string path){return !String.IsNullOrEmpty(path)&&File.Exists(Path.Combine(path,"FengYin.exe"))&&File.Exists(Path.Combine(path,"libfluidsynth-3.dll"));}
    static string Find(){
        string key=@"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{BA041761-FF1B-4F84-B055-AE70EC8C883B}_is1";
        foreach(string p in new[]{Registry.GetValue(key,"InstallLocation","") as string,Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"风吟")})
            if(Valid(p))return p;
        using(var f=new OpenFileDialog()){
            f.Title="请选择电脑原版风吟目录里的 FengYin.exe";f.Filter="风吟|FengYin.exe";
            if(f.ShowDialog()==DialogResult.OK && Valid(Path.GetDirectoryName(f.FileName)))return Path.GetDirectoryName(f.FileName);
        }
        return null;
    }
    static void Tree(string src,string dest){
        if(!Directory.Exists(src)||(File.GetAttributes(src)&FileAttributes.ReparsePoint)!=0)return;
        Directory.CreateDirectory(dest);
        foreach(string file in Directory.GetFiles(src))File.Copy(file,Path.Combine(dest,Path.GetFileName(file)),false);
        foreach(string sub in Directory.GetDirectories(src))Tree(sub,Path.Combine(dest,Path.GetFileName(sub)));
    }
    void Launch(){
        try{
            if(ip.SelectedIndex<0){msg.Text="没有可用内网地址，接入路由器后重新打开。";return;}
            EndTest();
            if(Process.GetProcessesByName("FengYin").Length>0||Bound()){msg.Text="请退出运行中的风吟，包括托盘图标，再点击启动。";return;}
            string src=Find(); if(src==null){msg.Text="需要装有完整风吟 1.4.2 的测试电脑。";return;}
            string bin=Path.Combine(here,"Pilot.bin");
            if(!File.Exists(bin)){msg.Text="请先解压整个压缩包，保留 Pilot.bin。";return;}
            if(here.StartsWith(Path.GetFullPath(src).TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase))throw new Exception("请将测试包解压到原安装目录之外。");
            string dest=Path.Combine(here,"LAN-"+File.GetLastWriteTimeUtc(bin).Ticks);
            string exe=Path.Combine(dest,"FengYin.exe");
            if(!File.Exists(exe)){
                msg.Text="正在准备独立副本，请稍候…";msg.Refresh();
                string tmp=dest+"-"+Guid.NewGuid().ToString("N");
                Directory.CreateDirectory(tmp);
                foreach(var f in Directory.GetFiles(src,"*.dll"))File.Copy(f,Path.Combine(tmp,Path.GetFileName(f)));
                foreach(var sub in new[]{"VLC","SF2","BluetoothMIDI"})Tree(Path.Combine(src,"components",sub),Path.Combine(tmp,"components",sub));
                foreach(var name in new[]{"dependencies-generation.txt","score-library-path.txt","FengYinRecorder.exe","FengYinScreenCapture.exe"})
                    if(File.Exists(Path.Combine(src,name)))File.Copy(Path.Combine(src,name),Path.Combine(tmp,name));
                File.Copy(bin,Path.Combine(tmp,"FengYin.exe"));
                Directory.Move(tmp,dest);
            }
            pin.Text=checkedCode??Code();checkedCode=null;test.Enabled=false;
            var p=new ProcessStartInfo(exe){WorkingDirectory=dest,UseShellExecute=false};
            p.EnvironmentVariables["FY_LAN_PIN"]=pin.Text;
            p.EnvironmentVariables["FY_LAN_IP"]=ip.Text.Split(' ')[0];
            child=Process.Start(p);ip.Enabled=run.Enabled=false;timer.Start();
            msg.Text="等待风吟启动。若防火墙提示，请仅允许家庭专用网络。";
        }catch(Exception ex){test.Enabled=true;msg.Text=ex.Message;}
    }
    [STAThread]static int Main(string[] args){
        Application.EnableVisualStyles();
        if(args.Length>0&&args[0]=="--check"){
            if(!Private(IPAddress.Parse("192.168.0.1"))||Private(IPAddress.Parse("172.32.0.1"))||Code().Length!=8)return 1;
            byte[] b=new byte[16];b[0]=70;b[1]=89;b[2]=48;b[3]=49;b[8]=1;b[10]=42;b[12]=123;
            BitConverter.GetBytes(12345678).CopyTo(b,4);
            if(Reply(b,"12345679")!=-1 || Reply(b,"12345678")!=1 || b[8]!=4 || b[12]!=123 || Reply(b,"12345678")!=0)return 2;
            using(var f=new Start()){f.CreateControl();}
            return 0;
        }
        Application.Run(new Start());return 0;
    }
}
